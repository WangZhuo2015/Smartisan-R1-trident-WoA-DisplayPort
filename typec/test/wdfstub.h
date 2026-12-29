/* Win64 user-mode harness, ONLY for exercising this driver's callback wiring.
 * Not a kernel simulator. In particular we cannot test PnP ordering, IRQL,
 * the self-target path, device ACLs, teardown guarantees or stack visibility. */
#pragma once
#include "fake.h"
#define R1_HOST_TEST
#define UNREFERENCED_PARAMETER(x) ((void)(x))
typedef void *WDFDRIVER,*WDFDEVICE,*PWDFDEVICE_INIT,*WDFWORKITEM,*WDFIOTARGET;
typedef void *PDRIVER_OBJECT,*PDEVICE_OBJECT;
typedef int WDF_POWER_DEVICE_STATE,KSPIN_LOCK;
typedef uint64_t ULONG_PTR;
typedef wchar_t WCHAR,*PWSTR;
typedef struct { USHORT Length; PWSTR Buffer; } UNICODE_STRING,*PUNICODE_STRING;
typedef struct { GUID Event; } DEVICE_INTERFACE_CHANGE_NOTIFICATION,*PDEVICE_INTERFACE_CHANGE_NOTIFICATION;
typedef struct {
    struct { struct {const GUID *InterfaceType; USHORT Version,Size; INTERFACE *Interface; PVOID InterfaceSpecificData;} QueryInterface; } Parameters;
} IO_STACK_LOCATION,*PIO_STACK_LOCATION;
typedef struct IRP {
    IO_STACK_LOCATION current,next;
    int PendingReturned,RequestorMode,pending,skip;
    struct {NTSTATUS Status;} IoStatus;
    NTSTATUS (*complete)(PDEVICE_OBJECT,struct IRP *,PVOID);
} *PIRP;
typedef NTSTATUS DRIVER_INITIALIZE(PDRIVER_OBJECT,PUNICODE_STRING);
typedef NTSTATUS EVT_WDF_DRIVER_DEVICE_ADD(WDFDRIVER,PWDFDEVICE_INIT);
typedef NTSTATUS EVT_WDFDEVICE_WDM_IRP_PREPROCESS(WDFDEVICE,PIRP);
typedef NTSTATUS IO_COMPLETION_ROUTINE(PDEVICE_OBJECT,PIRP,PVOID);
typedef NTSTATUS EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT(WDFDEVICE);
typedef VOID EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP(WDFDEVICE);
typedef NTSTATUS EVT_WDF_DEVICE_D0_ENTRY(WDFDEVICE,WDF_POWER_DEVICE_STATE);
typedef EVT_WDF_DEVICE_D0_ENTRY EVT_WDF_DEVICE_D0_EXIT;
typedef VOID EVT_WDF_WORKITEM(WDFWORKITEM);
typedef NTSTATUS (*PNPCALL)(PVOID,PVOID);
typedef struct {int ShareAccess;} WDF_IO_TARGET_OPEN_PARAMS;
typedef struct {void *b;SIZE_T len;} WDF_MEMORY_DESCRIPTOR;
typedef int WDF_REQUEST_SEND_OPTIONS;
typedef struct {int AutomaticSerialization;EVT_WDF_WORKITEM *run;} WDF_WORKITEM_CONFIG;
typedef struct {WDFDEVICE ParentObject;} WDF_OBJECT_ATTRIBUTES;
typedef struct {EVT_WDF_DRIVER_DEVICE_ADD *add;} WDF_DRIVER_CONFIG;
typedef struct {
    EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT *EvtDeviceSelfManagedIoInit;
    EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP *EvtDeviceSelfManagedIoCleanup;
    EVT_WDF_DEVICE_D0_ENTRY *EvtDeviceD0Entry;
    EVT_WDF_DEVICE_D0_EXIT *EvtDeviceD0Exit;
} WDF_PNPPOWER_EVENT_CALLBACKS;
static const GUID GUID_DEVICE_INTERFACE_ARRIVAL={1,0,0,{0}},GUID_DEVICE_INTERFACE_REMOVAL={2,0,0,{0}};
enum {TRUE=1,FALSE=0,KernelMode=0,IRP_MN_QUERY_INTERFACE=8,IRP_MJ_PNP=27,
      STATUS_CONTINUE_COMPLETION=0,PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES=1,
      GENERIC_READ=1,GENERIC_WRITE=2,EventCategoryDeviceInterfaceChange=1,
      FILE_DEVICE_UNKNOWN=0x22,METHOD_BUFFERED=0,FILE_READ_ACCESS=1,FILE_WRITE_ACCESS=2 };
#define CTL_CODE(t,f,m,a) (((t)<<16)|((a)<<14)|((f)<<2)|(m))
#define WDF_NO_OBJECT_ATTRIBUTES NULL
#define WDF_NO_HANDLE NULL
static struct {
    int driver,dev,work,queued,locking,refs,target,open,host,ready,filters,reg,inventory;
    int failEnum,failReg,failOpen,failWork,duplicateTarget;
    int submits,cmd[64],status,insideSnapshot;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    EVT_WDF_DRIVER_DEVICE_ADD *add;
    EVT_WDFDEVICE_WDM_IRP_PREPROCESS *pre;
    EVT_WDF_WORKITEM *worker;
    PNPCALL callback;
} os;
#define KeInitializeSpinLock(x) (*(x)=0)
#define KeAcquireSpinLock(l,k) do{assert(!os.locking && !*(l));os.locking=*(l)=1;*(k)=0;}while(0)
#define KeReleaseSpinLock(l,k) do{assert(!(k) && *(l) && os.locking);os.locking=*(l)=0;}while(0)
#define IoGetCurrentIrpStackLocation(p) (&(p)->current)
#define IoGetNextIrpStackLocation(p) (&(p)->next)
#define IoCopyCurrentIrpStackLocationToNext(p) ((p)->next=(p)->current)
#define IoSkipCurrentIrpStackLocation(p) ((p)->skip=1)
#define IoSetCompletionRoutine(p,f,c,a,b,d) ((p)->complete=(f))
#define IoMarkIrpPending(p) ((p)->pending=1)
#define WdfDeviceWdmGetDeviceObject(d) (d)
#define WdfDriverWdmGetDriverObject(d) (d)
#define WdfDeviceGetDriver(d) (&os.driver)
#define ObReferenceObject(p) do{assert(!os.locking && p==&os.dev);++os.refs;}while(0)
#define ObDereferenceObjectDeferDelete(p) do{assert(!os.locking && p==&os.dev && os.refs>0);--os.refs;}while(0)
#define WDF_DRIVER_CONFIG_INIT(c,f) ((c)->add=(f))
#define WdfDriverCreate(o,p,a,c,h) ((void)(o),(void)(p),os.add=(c)->add,0)
#define WdfFdoInitSetFilter(i) (++os.filters)
#define WdfDeviceInitAssignWdmIrpPreprocessCallback(i,f,j,m,n) (assert(*(m)==8 && (j)==27 && (n)==1),os.pre=(f),0)
#define WDF_PNPPOWER_EVENT_CALLBACKS_INIT(c) memset(c,0,sizeof(*(c)))
#define WdfDeviceInitSetPnpPowerEventCallbacks(i,c) (os.pnp=*(c))
#define WdfDeviceCreate(i,a,d) ((void)(i),*(d)=&os.dev,0)
#define WDF_WORKITEM_CONFIG_INIT(c,f) ((c)->run=(f))
#define WDF_OBJECT_ATTRIBUTES_INIT(a) memset(a,0,sizeof(*(a)))
#define WdfWorkItemCreate(c,a,w) (os.failWork?-1:(assert((a)->ParentObject==&os.dev && !(c)->AutomaticSerialization),os.worker=(c)->run,*(w)=&os.work,0))
#define WdfWorkItemEnqueue(w) do{assert(os.locking && (w)==&os.work && !os.queued);os.queued=1;}while(0)
static void drainWork(void){assert(!os.locking);if(os.queued){os.queued=0;os.worker(&os.work);}assert(!os.queued);}
#define WdfWorkItemFlush(w) drainWork()
#define WdfIoTargetClose(t) do{assert(!os.locking && (t)==&os.target && os.open);os.open=0;}while(0)
#define WdfObjectDelete(t) do{assert(!os.locking && (t)==&os.target && !os.open);}while(0)
#define WdfIoTargetCreate(d,a,t) (assert(!os.locking && d==&os.dev && !os.open),*(t)=&os.target,0)
#define WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(p,l,a) do{assert((a)==3 && (l)->Length);(p)->ShareAccess=1;}while(0)
static void duringOpen(void);
#define WdfIoTargetOpen(t,p) (os.failOpen?-1:(assert(!(p)->ShareAccess),os.open=1,duringOpen(),0))
#define RtlInitUnicodeString(l,p) do{(l)->Buffer=(p);(l)->Length=(USHORT)(sizeof(WCHAR)*wcslen(p));}while(0)
#define ExFreePool(p) ((void)(p))
#define WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(d,p,l) do{(d)->b=(p);(d)->len=(l);}while(0)
#define WDF_REQUEST_SEND_OPTIONS_INIT(o,v) (*(o)=0)
#define WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(o,v) (*(o)=1)
#define WdfIoTargetSendIoctlSynchronously(t,r,c,i,o,op,n) (assert(*(op)==1),sendReport(t,c,o,n))
#define IoRegisterPlugPlayNotification(e,f,i,d,cb,ctx,regptr) registerHost(f,i,cb,ctx,regptr)
#define IoUnregisterPlugPlayNotificationEx(regptr) do{assert(!os.locking && os.reg && (regptr)==&os.reg);os.reg=0;os.callback=NULL;}while(0)
static NTSTATUS registerHost(int,PVOID,PNPCALL,PVOID,PVOID *);
static NTSTATUS IoGetDeviceInterfaces(const GUID *,PDEVICE_OBJECT,unsigned,PWSTR *);
static NTSTATUS WdfDeviceWdmDispatchPreprocessedIrp(WDFDEVICE,PIRP);
static NTSTATUS sendReport(WDFIOTARGET,unsigned,WDF_MEMORY_DESCRIPTOR *,ULONG_PTR *);
