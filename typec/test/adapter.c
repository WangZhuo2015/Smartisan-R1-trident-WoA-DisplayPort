/* A qcusbc client, a single PMIC provider and real forwarding code.
 * The caller and provider may call back before the first call returns. */
#include "fake.h"
static int locked,changes,pins;
static KIRQL R1Lock(void){assert(!locked);locked=1;return 0;}
static void R1Unlock(KIRQL was){assert(!was && locked);locked=0;}
static void R1Changed(void){assert(locked);changes++;}
static void R1Unpin(PVOID token){assert(token==&pins && !locked && pins==1);pins--;}
#include "../src/relay.h"

static int refs,rx,totalTx,totalRead,resultCode,detailCode,client;
static R1_TABLE q;
static R1_TABLE *provider;
static UCHAR *early;
static int failTransmit;
static void take(void *ctx){assert(!locked && ctx==&refs);++refs;}
static void drop(void *ctx){assert(!locked && ctx==&refs && refs>0);--refs;}
static NTSTATUS tx(UCHAR r,UCHAR n,PUCHAR data,PULONG detail){
    assert(!locked && r && n && data && refs>0);
    ++totalTx;
    *detail=(ULONG)detailCode;
    if(r==0x50 && early){
        UCMTCPCI_PORT_CONTROLLER_RECEIVE_BUFFER b={0};
        memcpy(&b,early,8);
        UCMTCPCI_PORT_CONTROLLER_ALERT_DATA a={.Size=16,.AlertType=3};
        a.ReceiveBuffer=&b;
        provider->Alert(&client,1,&a);
        assert(!R1Desired(&Bus.m));
        if(failTransmit==1)*detail=4;
        if(failTransmit==2){a.AlertType=5;provider->Alert(&client,1,&a);}
        if(failTransmit==3){a.AlertType=4;provider->Alert(&client,1,&a);}
    }
    return resultCode;
}
static NTSTATUS readData(UCHAR r,UCHAR n,PUCHAR data,PULONG detail){
    assert(!locked && r==0x1d && n==1 && refs>0);
    ++totalRead;data[0]=9;*detail=(ULONG)detailCode;
    return resultCode;
}
static void alert(PVOID context,SIZE_T n,PUCMTCPCI_PORT_CONTROLLER_ALERT_DATA a){
    assert(context==&client && !locked && n && a);
    ++rx;
    if(n==1 && a->AlertType==1){
        UCHAR ctl=1;
        ULONG detail=0;
        assert(q.Write(0x19,1,&ctl,&detail)==0 && !detail);
    }
}
static void acquire(int fail){
    q=(R1_TABLE){.Alert=alert};
    GUID wrong={0};
    assert(!R1Match(&wrong,1,sizeof q,&q,&client));
    assert(!R1Match(&R1BusId,1,48,&q,&client));
    assert(!R1Match(&R1BusId,2,sizeof q,&q,&client));
    assert(!R1Match(&R1BusId,1,sizeof q,&q,NULL));
    assert(R1Match(&R1BusId,1,sizeof q,&q,&client));
    assert(!pins);pins++;
    KIRQL k=R1Lock();
    provider=R1Begin(&q,&client,&pins);
    assert(provider && provider!=&q && provider->Alert!=q.Alert);
    assert(!R1Begin(&q,&client,&pins));
    R1Unlock(k);
    if(!fail){
        provider->Header=(INTERFACE){56,1,&refs,take,drop};
        provider->Write=tx;provider->Read=readData;
        take(&refs);
    }
    R1Complete(!fail);
    assert(q.Alert==alert);
    if(fail){assert(!pins && !refs && !q.Write);return;}
    assert(pins && q.Header.Context==&refs && q.Write!=tx && q.Read!=readData);
}
static void sendByte(UCHAR reg,UCHAR v){
    ULONG detail=0;
    assert(q.Write(reg,1,&v,&detail)==resultCode && detail==(ULONG)detailCode);
}
static void inFlight(void){
    for(int fault=0;fault<4;fault++){
        UCHAR enter[]={6,0x6f,0x1d,4,0x81,1,0xff},entered[]={7,0,0x4f,0x18,0x44,0x81,1,0xff};
        UCHAR config[]={10,0x6f,0x21,0x11,0x81,1,0xff,6,4,0,0};
        UCHAR confirmed[]={7,0,0x4f,0x1c,0x51,0x81,1,0xff},sop=0x30;
        ULONG detail=0;
        acquire(0);
        UCMTCPCI_PORT_CONTROLLER_ALERT_DATA a={.Size=16,.AlertType=1};
        a.CCStatus.AsUInt8=9;provider->Alert(&client,1,&a);
        early=entered;failTransmit=0;
        assert(!q.Write(0x51,sizeof enter,enter,&detail));
        sendByte(0x50,sop);
        assert(Bus.m.slot==1);
        sendByte(0x18,0x6b);
        early=confirmed;failTransmit=fault;
        assert(!q.Write(0x51,sizeof config,config,&detail));
        assert(!q.Write(0x50,1,&sop,&detail));
        assert(R1Desired(&Bus.m)==(fault?0u:4u));
        early=NULL;
        a.CCStatus.AsUInt8=16;provider->Alert(&client,1,&a);
        q.Header.InterfaceDereference(&refs);
        assert(!refs && !pins);
        /* Next iteration starts with an independent initial inventory. */
        memset(&Bus,0,sizeof Bus);
    }
}
int main(void){
    acquire(1);
    acquire(0);
    q.Header.InterfaceReference(&refs);
    assert(refs==2);
    q.Header.InterfaceDereference(&refs);
    assert(refs==1 && pins);
    UCMTCPCI_PORT_CONTROLLER_ALERT_DATA a={.Size=16,.AlertType=1};
    a.CCStatus.AsUInt8=9;
    provider->Alert(&client,1,&a);
    assert(rx==1 && totalTx==1 && Bus.m.side==2 && Bus.m.tcpc==2);
    UCHAR b=0;
    ULONG detail=0;
    assert(!q.Read(0x1d,1,&b,&detail) && totalRead==1 && b==9);
    resultCode=-1;sendByte(0x18,0x6b);assert(!Bus.m.mux);
    detailCode=4;resultCode=0;sendByte(0x18,0x6b);assert(!Bus.m.mux);
    detailCode=0;sendByte(0x18,0x6b);assert(Bus.m.mux==11);
    assert(totalTx==4);
    a.AlertType=4;
    provider->Alert(&client,1,&a);
    assert(rx==2 && !Bus.m.mux);
    q.Header.InterfaceDereference(&refs);
    assert(!refs && !pins && changes);
    acquire(0);
    q.Header.InterfaceDereference(&refs);
    assert(!refs && !pins);
    inFlight();
    puts("PASS v1 query, nested response before TX return, status, reference balance");
    return 0;
}
