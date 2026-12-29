/* R1, single PTCC. Additive KMDF device filter for the negotiated v1
 * interface. The Qualcomm function drivers and Windows PD engine remain
 * the only producers of TCPCI requests and USB role changes. */
#if !defined(R1_HOST_TEST)
#include <ntddk.h>
#include <wdf.h>
#include <UcmTcpciCx.h>
#include <wdmguid.h>
#endif
#include "work.h"
#include "io.h"

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD R1Add;
EVT_WDFDEVICE_WDM_IRP_PREPROCESS R1Query;
IO_COMPLETION_ROUTINE R1Returned;
EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT R1Start;
EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP R1End;
EVT_WDF_DEVICE_D0_ENTRY R1On;
EVT_WDF_DEVICE_D0_EXIT R1Off;
EVT_WDF_WORKITEM R1Worker;

static const GUID Rt54={0x77c51374,0xa460,0x4172,{0xab,0x33,0xaa,0x71,0x5a,0x82,0x95,0x44}};
/* GUID_DEVINTERFACE_USB_HOST_CONTROLLER from usbiodef.h, not a hub ID. */
static const GUID UsbHost={0x3abf6f2d,0x71c4,0x462a,{0x8a,0x92,0x1e,0x68,0x61,0xe6,0xaf,0x27}};
static struct {
    KSPIN_LOCK lock;
    WDFDEVICE device;
    WDFWORKITEM worker;
    PVOID registration;
    int ready,powered,hostEvent;
    WDFIOTARGET target;              /* passive worker only */
} Port;

static KIRQL R1Lock(void){
    KIRQL old;
    KeAcquireSpinLock(&Port.lock,&old);
    return old;
}
static void R1Unlock(KIRQL old){KeReleaseSpinLock(&Port.lock,old);}
static void R1Unpin(PVOID object){ObDereferenceObjectDeferDelete(object);}
static void R1Changed(void);
#include "relay.h"

static void R1Close(void){
    if(!Port.target)return;
    WdfIoTargetClose(Port.target);
    WdfObjectDelete(Port.target);
    Port.target=NULL;
}
static int R1OpenTarget(void){
    PWSTR links=NULL;
    NTSTATUS status=IoGetDeviceInterfaces(&Rt54,NULL,0,&links);
    if(!NT_SUCCESS(status))return 0;
    if(!links)return 0;
    UNICODE_STRING link;
    RtlInitUnicodeString(&link,links);
    if(!link.Length || links[link.Length/sizeof(WCHAR)+1]){
        ExFreePool(links);
        return 0;
    }
    WDFIOTARGET target=NULL;
    status=WdfIoTargetCreate(Port.device,WDF_NO_OBJECT_ATTRIBUTES,&target);
    if(NT_SUCCESS(status)){
        WDF_IO_TARGET_OPEN_PARAMS open;
        WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&open,&link,GENERIC_READ|GENERIC_WRITE);
        open.ShareAccess=0;
        status=WdfIoTargetOpen(target,&open);
        if(NT_SUCCESS(status))Port.target=target;
        else WdfObjectDelete(target);
    }
    ExFreePool(links);
    return NT_SUCCESS(status);
}
static int R1Send(unsigned cmd){
    if(!Port.target || !((cmd>=3 && cmd<=6) || cmd==R1_RESTORE))return 0;
    ULONG code=CTL_CODE(FILE_DEVICE_UNKNOWN,0x800u+cmd,METHOD_BUFFERED,FILE_READ_ACCESS|FILE_WRITE_ACCESS);
    R1_REPORT r={0};
    ULONG_PTR bytes=0;
    WDF_MEMORY_DESCRIPTOR out;
    WDF_REQUEST_SEND_OPTIONS opt;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&out,&r,sizeof r);
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt,WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&opt,WDF_REL_TIMEOUT_IN_SEC(3));
    NTSTATUS status=WdfIoTargetSendIoctlSynchronously(Port.target,NULL,code,NULL,&out,&opt,&bytes);
    return NT_SUCCESS(status) && R1ReportOK(&r,bytes,cmd);
}

static R1_WANT R1Requested(void){
    unsigned command=(Port.ready && Port.powered && Bus.valid)?R1Desired(&Bus.m):0;
    R1_WANT w={command,Bus.m.epoch};
    return w;
}
static void R1Queue(void){WdfWorkItemEnqueue(Port.worker);}
static void R1CommitRoute(void){R1Committing(&Bus.m);}
#include "worker.h"
VOID R1Worker(WDFWORKITEM item){
    UNREFERENCED_PARAMETER(item);
    R1Drain();
}

/* Postprocess this one PnP contract. No extra QueryInterface, no new PMIC
 * registration, no stack searches, and no client above UcmTcpciCx. */
NTSTATUS R1Returned(PDEVICE_OBJECT device,PIRP irp,PVOID context){
    UNREFERENCED_PARAMETER(device);
    UNREFERENCED_PARAMETER(context);
    if(irp->PendingReturned)IoMarkIrpPending(irp);
    R1Complete(NT_SUCCESS(irp->IoStatus.Status));
    return STATUS_CONTINUE_COMPLETION;
}
NTSTATUS R1Query(WDFDEVICE device,PIRP irp){
    PIO_STACK_LOCATION frame=IoGetCurrentIrpStackLocation(irp);
    R1_TABLE *q=(R1_TABLE *)frame->Parameters.QueryInterface.Interface;
    PVOID client=frame->Parameters.QueryInterface.InterfaceSpecificData;
    R1_TABLE *offer=NULL;
    if(irp->RequestorMode==KernelMode &&
       R1Match(frame->Parameters.QueryInterface.InterfaceType,
               frame->Parameters.QueryInterface.Version,
               frame->Parameters.QueryInterface.Size,q,client)){
        PDEVICE_OBJECT pin=WdfDeviceWdmGetDeviceObject(device);
        ObReferenceObject(pin);
        KIRQL old=R1Lock();
        if(Port.ready && device==Port.device){
            offer=R1Begin(q,client,pin);
            if(!offer && Bus.valid){
                /* The single callback slot can no longer be attributed to
                 * one client. Relay existing references, retire its route. */
                Bus.valid=0;
                R1Stop(&Bus.m);
                R1Changed();
            }
        }
        R1Unlock(old);
        if(!offer)R1Unpin(pin);
    }
    if(offer){
        IoCopyCurrentIrpStackLocationToNext(irp);
        IoGetNextIrpStackLocation(irp)->Parameters.QueryInterface.Interface=&offer->Header;
        IoSetCompletionRoutine(irp,R1Returned,NULL,TRUE,TRUE,TRUE);
    }else IoSkipCurrentIrpStackLocation(irp);
    return WdfDeviceWdmDispatchPreprocessedIrp(device,irp);
}

static NTSTATUS NTAPI R1HostChange(PVOID event,PVOID context){
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION e=event;
    int arriving=IsEqualGUID(&e->Event,&GUID_DEVICE_INTERFACE_ARRIVAL);
    if(!arriving && !IsEqualGUID(&e->Event,&GUID_DEVICE_INTERFACE_REMOVAL))return STATUS_SUCCESS;
    KIRQL old=R1Lock();
    if(context==Port.device){
        Port.hostEvent=1;
        R1Host(&Bus.m,(unsigned)arriving);
        R1Changed();
    }
    R1Unlock(old);
    return STATUS_SUCCESS;
}
NTSTATUS R1On(WDFDEVICE device,WDF_POWER_DEVICE_STATE from){
    UNREFERENCED_PARAMETER(from);
    KIRQL old=R1Lock();
    if(device==Port.device)Port.powered=1;
    R1Unlock(old);
    return STATUS_SUCCESS;
}
NTSTATUS R1Off(WDFDEVICE device,WDF_POWER_DEVICE_STATE to){
    UNREFERENCED_PARAMETER(to);
    KIRQL old=R1Lock();
    if(device==Port.device){
        Port.powered=0;
        R1Stop(&Bus.m);
        R1Changed();
    }
    R1Unlock(old);
    return STATUS_SUCCESS;
}
NTSTATUS R1Start(WDFDEVICE device){
    /* EvtDeviceSelfManagedIoInit follows the first D0 entry. Receiving the
     * initial interface inventory here is intentional. Never gate stock PMIC
     * start on the availability of an optional board extension. */
    KIRQL old=R1Lock();
    if(Port.device){
        R1Unlock(old);
        return STATUS_SUCCESS;
    }
    Port.device=device;
    Port.powered=1;
    Port.hostEvent=0;
    R1Unlock(old);

    WDF_WORKITEM_CONFIG cfg;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_WORKITEM_CONFIG_INIT(&cfg,R1Worker);
    cfg.AutomaticSerialization=FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject=device;
    NTSTATUS status=WdfWorkItemCreate(&cfg,&attr,&Port.worker);
    if(!NT_SUCCESS(status))return STATUS_SUCCESS;
    /* Subscribe first, then read the current state. Never infer that the
     * host is absent merely because no callback has arrived yet. A callback
     * during enumeration wins over the possibly stale initial snapshot. */
    PVOID subscription=NULL;
    status=IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,0,(PVOID)&UsbHost,
        WdfDriverWdmGetDriverObject(WdfDeviceGetDriver(device)),R1HostChange,
        device,&subscription);
    if(!NT_SUCCESS(status))return STATUS_SUCCESS;
    Port.registration=subscription;
    PWSTR hosts=NULL;
    status=IoGetDeviceInterfaces(&UsbHost,NULL,0,&hosts);
    if(!NT_SUCCESS(status) || !hosts)return STATUS_SUCCESS;
    int present=hosts[0]!=0;
    ExFreePool(hosts);
    old=R1Lock();
    if(!Port.hostEvent)R1Host(&Bus.m,(unsigned)present);
    Port.ready=1;
    R1Unlock(old);
    return STATUS_SUCCESS;
}
VOID R1End(WDFDEVICE device){
    KIRQL old=R1Lock();
    if(device!=Port.device){R1Unlock(old);return;}
    Port.ready=Port.powered=0;
    Bus.valid=0;
    R1Stop(&Bus.m);
    R1Changed();
    R1Unlock(old);
    if(Port.registration)IoUnregisterPlugPlayNotificationEx(Port.registration);
    if(Port.worker)WdfWorkItemFlush(Port.worker);
    old=R1Lock();
    Port.registration=NULL;
    Port.worker=NULL;
    Port.device=NULL;
    R1Unlock(old);
}
NTSTATUS R1Add(WDFDRIVER driver,PWDFDEVICE_INIT init){
    UNREFERENCED_PARAMETER(driver);
    WdfFdoInitSetFilter(init);
    UCHAR minor=IRP_MN_QUERY_INTERFACE;
    NTSTATUS status=WdfDeviceInitAssignWdmIrpPreprocessCallback(init,R1Query,IRP_MJ_PNP,&minor,1);
    if(!NT_SUCCESS(status))return status;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDeviceSelfManagedIoInit=R1Start;
    pnp.EvtDeviceSelfManagedIoCleanup=R1End;
    pnp.EvtDeviceD0Entry=R1On;
    pnp.EvtDeviceD0Exit=R1Off;
    WdfDeviceInitSetPnpPowerEventCallbacks(init,&pnp);
    WDFDEVICE device;
    return WdfDeviceCreate(&init,WDF_NO_OBJECT_ATTRIBUTES,&device);
}
NTSTATUS DriverEntry(PDRIVER_OBJECT object,PUNICODE_STRING path){
    WDF_DRIVER_CONFIG cfg;
    KeInitializeSpinLock(&Port.lock);
    WDF_DRIVER_CONFIG_INIT(&cfg,R1Add);
    return WdfDriverCreate(object,path,WDF_NO_OBJECT_ATTRIBUTES,&cfg,WDF_NO_HANDLE);
}
