/* Sole R1 PTCC <-> UCP0 query, v1. This is the driver-defined interface,
 * not the public UcmTcpciCx object. Bind only during IRP_MN_QUERY_INTERFACE.
 * Nothing in the provider's own table, objects or code is ever modified. */
#pragma once
#include "mux.h"
typedef NTSTATUS (NTAPI *R1_ACCESS)(UCHAR,UCHAR,PUCHAR,PULONG);
typedef VOID (NTAPI *R1_ALERT)(PVOID,SIZE_T,PUCMTCPCI_PORT_CONTROLLER_ALERT_DATA);
typedef struct {
    INTERFACE Header;
    R1_ACCESS Write,Read;
    R1_ALERT Alert;
} R1_TABLE;
C_ASSERT(sizeof(R1_TABLE)==56);
C_ASSERT(FIELD_OFFSET(R1_TABLE,Write)==32);
C_ASSERT(FIELD_OFFSET(R1_TABLE,Read)==40);
C_ASSERT(FIELD_OFFSET(R1_TABLE,Alert)==48);
C_ASSERT(sizeof(UCMTCPCI_PORT_CONTROLLER_ALERT_DATA)==16);
C_ASSERT(FIELD_OFFSET(UCMTCPCI_PORT_CONTROLLER_ALERT_DATA,ReceiveBuffer)==8);
C_ASSERT(sizeof(UCMTCPCI_PORT_CONTROLLER_RECEIVE_BUFFER)==32);
static const GUID R1BusId={0x151cc35b,0x90e7,0x4798,{0xa7,0xed,0xe1,0x56,0xde,0x92,0xa0,0x49}};

/* No context argument in either transfer routine. This is deliberately a
 * single physical port. Keep the binding until the last reference AND the
 * last in-flight call are gone. Never call either vendor driver under lock. */
static struct {
    R1_MUX m;
    R1_TABLE lower,*request;
    R1_ALERT upstream;
    PVOID client,pin;
    ULONG refs,calls;
    unsigned transferId,issuingSop;
    R1_U8 early[8];
    int valid;
} Bus;

static void R1Observe(R1_MUX *m,SIZE_T n,PUCMTCPCI_PORT_CONTROLLER_ALERT_DATA a){
    if(!a || !n || n>12)return;
    for(SIZE_T i=0;i<n;i++,a++){
        if(a->Size!=sizeof(*a))continue;
        switch(a->AlertType){
        case UcmTcpciPortControllerAlertCCStatus:
            R1Cc(m,a->CCStatus.AsUInt8);
            break;
        case UcmTcpciPortControllerAlertReceiveSOPMessageStatus:
            if(a->ReceiveBuffer && a->ReceiveBuffer->ReceiveByteCount<sizeof(*a->ReceiveBuffer)){
                const R1_U8 *b=(const R1_U8 *)a->ReceiveBuffer;
                /* The provider may deliver an ACK synchronously before its
                 * TRANSMIT call returns. Save a matching VDM response, never
                 * the provider's buffer. Reuse normal validation after success. */
                if(Bus.issuingSop && !Bus.early[0] && m->size>=7 && b[0]==7 &&
                   !b[1] && (b[2]&63)==15 && (b[3]&240)==16 && (b[4]&192) &&
                   !((R1Word(b+4)^R1Word(m->tx+3))&0xffff871fu))
                    RtlCopyMemory(Bus.early,b,sizeof Bus.early);
                else R1Received(m,b,1u+b[0]);
            }
            break;
        case UcmTcpciPortControllerAlertTransmitSOPMessageDiscarded:
        case UcmTcpciPortControllerAlertTransmitSOPMessageFailed:
            R1CancelTx(m);
            break;
        case UcmTcpciPortControllerAlertReceivedHardReset:
        case UcmTcpciPortControllerAlertRxBufferOverflow:
        case UcmTcpciPortControllerAlertFault:
            R1LoseLink(m);
            break;
        default:break;
        }
    }
}

static void R1Leave(KIRQL old){
    PVOID pin=NULL;
    if(--Bus.calls==0 && !Bus.refs && !Bus.request){
        pin=Bus.pin;Bus.pin=NULL;
    }
    R1Unlock(old);
    if(pin)R1Unpin(pin);
}
static VOID NTAPI R1Reference(PVOID context){
    KIRQL old=R1Lock();
    Bus.calls++;
    Bus.refs++;
    R1Unlock(old);
    Bus.lower.Header.InterfaceReference(context);
    R1Leave(R1Lock());
}
static VOID NTAPI R1Dereference(PVOID context){
    KIRQL old=R1Lock();
    Bus.calls++;
    if(!--Bus.refs){
        Bus.valid=0;
        R1Stop(&Bus.m);
        R1Changed();
    }
    R1Unlock(old);
    Bus.lower.Header.InterfaceDereference(context);
    R1Leave(R1Lock());
}
static NTSTATUS R1Access(int write,UCHAR r,UCHAR n,PUCHAR b,PULONG detail){
    KIRQL old=R1Lock();
    Bus.calls++;
    R1_ACCESS method=write?Bus.lower.Write:Bus.lower.Read;
    unsigned epoch=Bus.m.epoch;
    int tx=write && (r==0x50 || r==0x51);
    unsigned id=0;
    if(tx){
        id=++Bus.transferId;
        Bus.issuingSop=r==0x50 && b && n==1 && !(b[0]&7);
        Bus.early[0]=0;
    }
    R1Unlock(old);
    NTSTATUS status=method(r,n,b,detail);
    old=R1Lock();
    if(Bus.valid && epoch==Bus.m.epoch && (!tx || id==Bus.transferId)){
        int ok=status==STATUS_SUCCESS && detail && !*detail;
        R1Transfer(&Bus.m,write,r,b,n,ok);
        if(tx && ok && Bus.issuingSop && Bus.early[0] && Bus.m.wait)
            R1Received(&Bus.m,Bus.early,sizeof Bus.early);
        R1Changed();
    }
    if(tx && id==Bus.transferId)Bus.issuingSop=0;
    R1Leave(old);
    return status;
}
static NTSTATUS NTAPI R1Write(UCHAR r,UCHAR n,PUCHAR b,PULONG detail){
    return R1Access(1,r,n,b,detail);
}
static NTSTATUS NTAPI R1Read(UCHAR r,UCHAR n,PUCHAR b,PULONG detail){
    return R1Access(0,r,n,b,detail);
}
static VOID NTAPI R1Forward(PVOID client,SIZE_T n,PUCMTCPCI_PORT_CONTROLLER_ALERT_DATA a){
    KIRQL old=R1Lock();
    Bus.calls++;
    R1_ALERT notify=Bus.upstream;
    if(Bus.valid && client==Bus.client){
        R1Observe(&Bus.m,n,a);
        R1Changed();
    }
    R1Unlock(old);
    notify(client,n,a);
    R1Leave(R1Lock());
}

static int R1Match(const GUID *type,USHORT version,USHORT size,const R1_TABLE *q,PVOID client){
    return type && IsEqualGUID(type,&R1BusId) && version==1 && size==sizeof(*q)
        && client && q && q->Alert && q->Alert!=R1Forward && !q->Write && !q->Read;
}
/* Caller holds the spin lock. Keep the provider's exact opaque client token.
 * Only the scratch table goes down the stack. It remains valid if pended. */
static R1_TABLE *R1Begin(R1_TABLE *q,PVOID client,PVOID pin){
    if(Bus.pin || Bus.calls || Bus.request || Bus.refs)return NULL;
    Bus.pin=pin;
    Bus.request=q;
    Bus.lower=*q;
    Bus.upstream=q->Alert;
    Bus.client=client;
    Bus.lower.Alert=R1Forward;
    return &Bus.lower;
}
static void R1Complete(int success){
    KIRQL old=R1Lock();
    Bus.calls++;
    R1_TABLE *q=Bus.request;
    Bus.request=NULL;
    if(success){
        *q=Bus.lower;
        q->Alert=Bus.upstream;
        if(q->Header.Size==sizeof(*q) && q->Header.Version==1 &&
           q->Header.InterfaceReference && q->Header.InterfaceDereference &&
           q->Write && q->Read && Bus.lower.Alert==R1Forward){
            /* The returned interface already carries its initial reference. */
            Bus.refs=1;
            Bus.valid=1;
            q->Header.InterfaceReference=R1Reference;
            q->Header.InterfaceDereference=R1Dereference;
            q->Write=R1Write;
            q->Read=R1Read;
        }
    }
    R1Leave(old);
}
