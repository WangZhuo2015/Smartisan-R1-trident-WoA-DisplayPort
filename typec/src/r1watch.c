/* Observation only, on the one PTCC device of the R1. Pass the original
 * IRP and interface buffer down unaltered. Do not take an interface
 * reference, replace any callback or issue any port/chip transfer. */
#ifndef R1_HOST_TEST
#include <ntddk.h>
/* Clang emits the const WDF type descriptor as read-only. Keep it out
 * of the linker's writable .data section without silencing LNK4078. */
#ifdef __clang__
#define WDF_TYPE_DEFAULT_SECTION_NAME ".rdata$wdf"
#endif
#include <wdf.h>
#include <wdmguid.h>
#include <evntrace.h>
#endif
#include "log.h"

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD R1Add;
EVT_WDF_DRIVER_UNLOAD R1Unload;
EVT_WDFDEVICE_WDM_IRP_PREPROCESS R1Query;
IO_COMPLETION_ROUTINE R1Done;
EVT_WDF_DEVICE_D0_ENTRY R1On;
EVT_WDF_DEVICE_D0_EXIT R1Off;
EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT R1Start;
EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP R1End;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(W_PORT,GetPort)

/* Only test pointer presence. Avoid any assumption about their prototypes. */
typedef VOID (NTAPI *R1_SLOT)(VOID);
typedef struct {
    INTERFACE Header;
    R1_SLOT Write,Read,Alert;
} R1_TABLE;
C_ASSERT(sizeof(R1_TABLE)==56);
C_ASSERT(FIELD_OFFSET(R1_TABLE,Write)==32);
C_ASSERT(FIELD_OFFSET(R1_TABLE,Read)==40);
C_ASSERT(FIELD_OFFSET(R1_TABLE,Alert)==48);
typedef struct {
    const R1_TABLE *table;
    R1_SLOT offeredAlert;
    ULONG ref;
} R1_CALL;
static const GUID R1BusId={0x151cc35b,0x90e7,0x4798,{0xa7,0xed,0xe1,0x56,0xde,0x92,0xa0,0x49}};
static const GUID UsbHost={0x3abf6f2d,0x71c4,0x462a,{0x8a,0x92,0x1e,0x68,0x61,0xe6,0xaf,0x27}};
#define R1_TAG 0x31515752u

NTSTATUS R1Done(PDEVICE_OBJECT device,PIRP irp,PVOID context){
    UNREFERENCED_PARAMETER(device);
    R1_CALL *call=context;
    NTSTATUS status=irp->IoStatus.Status;
    if(irp->PendingReturned)IoMarkIrpPending(irp);
    ULONG bits=0,description=0;
    /* The caller owns the interface. Never access that memory on failure
     * or at elevated IRQL. In that case report status without any claims. */
    if(NT_SUCCESS(status) && KeGetCurrentIrql()==PASSIVE_LEVEL){
        const R1_TABLE *q=call->table;
        description=((ULONG)q->Header.Version<<16)|q->Header.Size;
        if(q->Header.Version==1 && q->Header.Size==sizeof(*q)){
            bits=1u|(q->Header.Context?2u:0u)|(q->Header.InterfaceReference?4u:0u)|
                 (q->Header.InterfaceDereference?8u:0u)|(q->Write?16u:0u)|
                 (q->Read?32u:0u)|((q->Alert && q->Alert==call->offeredAlert)?64u:0u);
        }
    }
    R1Note(W_RESULT,(ULONG)status,description,bits,call->ref);
    ExFreePoolWithTag(call,R1_TAG);
    return STATUS_CONTINUE_COMPLETION;
}
NTSTATUS R1Query(WDFDEVICE device,PIRP irp){
    PIO_STACK_LOCATION frame=IoGetCurrentIrpStackLocation(irp);
    const GUID *type=frame->Parameters.QueryInterface.InterfaceType;
    R1_CALL *call=NULL;
    if(irp->RequestorMode==KernelMode && KeGetCurrentIrql()==PASSIVE_LEVEL &&
       type && IsEqualGUID(type,&R1BusId)){
        USHORT v=frame->Parameters.QueryInterface.Version;
        USHORT n=frame->Parameters.QueryInterface.Size;
        const R1_TABLE *q=(const R1_TABLE *)frame->Parameters.QueryInterface.Interface;
        if(v==1 && n==sizeof(*q) && q){
            call=ExAllocatePool2(POOL_FLAG_NON_PAGED,sizeof(*call),R1_TAG);
            if(call){
                ULONG bits=(frame->Parameters.QueryInterface.InterfaceSpecificData?1u:0u)|
                           (q->Alert?2u:0u)|(!q->Write?4u:0u)|(!q->Read?8u:0u);
                call->table=q;
                call->offeredAlert=q->Alert;
                call->ref=R1Note(W_QUERY,v,n,bits,0);
            }
        }
        if(!call)R1Note(W_SKIP,v,n,!q?1u:v!=1 || n!=sizeof(*q)?2u:3u,0);
    }
    if(call){
        IoCopyCurrentIrpStackLocationToNext(irp);
        IoSetCompletionRoutine(irp,R1Done,call,TRUE,TRUE,TRUE);
    }else IoSkipCurrentIrpStackLocation(irp);
    return WdfDeviceWdmDispatchPreprocessedIrp(device,irp);
}

/* Same subscription then inventory as L. A callback during enumeration
 * wins over the possibly stale list. Append under the same lock so a
 * watcher can tell if the query arrived before registration completed. */
static NTSTATUS NTAPI R1HostChange(PVOID event,PVOID context){
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION e=event;
    ULONG up=IsEqualGUID(&e->Event,&GUID_DEVICE_INTERFACE_ARRIVAL)?1u:0u;
    if(!up && !IsEqualGUID(&e->Event,&GUID_DEVICE_INTERFACE_REMOVAL))return STATUS_SUCCESS;
    W_PORT *port=context;
    R1_RECORD rec={0,0,0,0,W_HOST,up,0,0,0};
    KIRQL old=R1Lock();
    port->present=up;
    port->seen=1;
    REGHANDLE handle=R1AppendLocked(&rec);
    R1Unlock(old);
    R1WriteLog(handle,&rec);
    return STATUS_SUCCESS;
}
NTSTATUS R1Start(WDFDEVICE device){
    W_PORT *port=GetPort(device);
    NTSTATUS status=IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,0,(PVOID)&UsbHost,
        WdfDriverWdmGetDriverObject(WdfDeviceGetDriver(device)),R1HostChange,port,&port->registration);
    if(!NT_SUCCESS(status)){
        port->registration=NULL;
        R1Note(W_WATCH,(ULONG)status,0,1,0);
        return STATUS_SUCCESS;
    }
    PWSTR links=NULL;
    status=IoGetDeviceInterfaces(&UsbHost,NULL,0,&links);
    ULONG present=0,count=0;
    int available=NT_SUCCESS(status) && links;
    if(available){
        for(PWSTR p=links;*p;p++){
            count++;
            while(*p)p++;
        }
        present=(count!=0);
        ExFreePool(links);
    }
    R1_RECORD rec={0,0,0,0,W_WATCH,(ULONG)status,0,0,0};
    KIRQL old=R1Lock();
    rec.detail=port->seen?port->present:present;
    rec.flags=(!available?2u:0u)|(port->seen?4u:0u)|(count>1?8u:0u);
    REGHANDLE handle=R1AppendLocked(&rec);
    R1Unlock(old);
    R1WriteLog(handle,&rec);
    return STATUS_SUCCESS;
}
VOID R1End(WDFDEVICE device){
    W_PORT *port=GetPort(device);
    if(port->registration)IoUnregisterPlugPlayNotificationEx(port->registration);
    port->registration=NULL;
    R1Note(W_END,0,0,0,0);
}
NTSTATUS R1On(WDFDEVICE device,WDF_POWER_DEVICE_STATE from){
    UNREFERENCED_PARAMETER(device);
    R1Note(W_ON,(ULONG)from,0,0,0);
    return STATUS_SUCCESS;
}
NTSTATUS R1Off(WDFDEVICE device,WDF_POWER_DEVICE_STATE to){
    UNREFERENCED_PARAMETER(device);
    R1Note(W_OFF,(ULONG)to,0,0,0);
    return STATUS_SUCCESS;
}
NTSTATUS R1Add(WDFDRIVER driver,PWDFDEVICE_INIT init){
    UNREFERENCED_PARAMETER(driver);
    WdfFdoInitSetFilter(init);
    UCHAR minor=IRP_MN_QUERY_INTERFACE;
    NTSTATUS status=WdfDeviceInitAssignWdmIrpPreprocessCallback(init,R1Query,IRP_MJ_PNP,&minor,1);
    if(!NT_SUCCESS(status))return status;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDeviceD0Entry=R1On;
    pnp.EvtDeviceD0Exit=R1Off;
    pnp.EvtDeviceSelfManagedIoInit=R1Start;
    pnp.EvtDeviceSelfManagedIoCleanup=R1End;
    WdfDeviceInitSetPnpPowerEventCallbacks(init,&pnp);
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr,W_PORT);
    WDFDEVICE device;
    status=WdfDeviceCreate(&init,&attr,&device);
    R1Note(W_ADD,(ULONG)status,0,0,0);
    return status;
}
VOID R1Unload(WDFDRIVER driver){
    UNREFERENCED_PARAMETER(driver);
    R1Unregister();
}
NTSTATUS DriverEntry(PDRIVER_OBJECT object,PUNICODE_STRING path){
    R1Register();
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg,R1Add);
    cfg.EvtDriverUnload=R1Unload;
    NTSTATUS status=WdfDriverCreate(object,path,WDF_NO_OBJECT_ATTRIBUTES,&cfg,WDF_NO_HANDLE);
    if(!NT_SUCCESS(status))R1Unregister();
    return status;
}
