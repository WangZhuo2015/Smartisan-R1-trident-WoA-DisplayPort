/* Host only. Only the APIs actually used by the observer are stubbed. */
#pragma once
#include "fake.h"
#include <stdlib.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
#define R1_HOST_TEST
#define UNREFERENCED_PARAMETER(x) ((void)(x))
typedef void *WDFDRIVER,*WDFDEVICE,*PWDFDEVICE_INIT,*WDFOBJECT,*PDRIVER_OBJECT,*PDEVICE_OBJECT,*PUNICODE_STRING;
typedef int WDF_POWER_DEVICE_STATE,KSPIN_LOCK;
typedef wchar_t *PWSTR;
typedef uint64_t ULONGLONG,REGHANDLE;
typedef const GUID *LPCGUID;
typedef void *PEVENT_FILTER_DESCRIPTOR;
typedef struct {int64_t QuadPart;} LARGE_INTEGER;
typedef struct {USHORT Id;UCHAR Version,Channel,Level,Opcode;USHORT Task;ULONGLONG Keyword;} EVENT_DESCRIPTOR;
typedef struct {const void *p;ULONG size;} EVENT_DATA_DESCRIPTOR;
typedef struct { GUID Event; } DEVICE_INTERFACE_CHANGE_NOTIFICATION,*PDEVICE_INTERFACE_CHANGE_NOTIFICATION;
typedef struct {
    struct { struct {const GUID *InterfaceType; USHORT Version,Size; INTERFACE *Interface; PVOID InterfaceSpecificData;} QueryInterface; } Parameters;
} IO_STACK_LOCATION,*PIO_STACK_LOCATION;
typedef struct IRP {
    IO_STACK_LOCATION current,next;
    PVOID ctx; int PendingReturned,RequestorMode,pending,skip;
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
typedef VOID EVT_WDF_DRIVER_UNLOAD(WDFDRIVER);
typedef NTSTATUS (*PNPCALL)(PVOID,PVOID);
typedef struct {EVT_WDF_DRIVER_DEVICE_ADD *add;EVT_WDF_DRIVER_UNLOAD *EvtDriverUnload;} WDF_DRIVER_CONFIG;
typedef VOID ETWENABLECALLBACK(LPCGUID,ULONG,UCHAR,ULONGLONG,ULONGLONG,PEVENT_FILTER_DESCRIPTOR,PVOID);
typedef struct {
    EVT_WDF_DEVICE_SELF_MANAGED_IO_INIT *EvtDeviceSelfManagedIoInit;
    EVT_WDF_DEVICE_SELF_MANAGED_IO_CLEANUP *EvtDeviceSelfManagedIoCleanup;
    EVT_WDF_DEVICE_D0_ENTRY *EvtDeviceD0Entry;
    EVT_WDF_DEVICE_D0_EXIT *EvtDeviceD0Exit;
} WDF_PNPPOWER_EVENT_CALLBACKS;
static const GUID GUID_DEVICE_INTERFACE_ARRIVAL={1,0,0,{0}},GUID_DEVICE_INTERFACE_REMOVAL={2,0,0,{0}};
enum {TRUE=1,FALSE=0,KernelMode=0,IRP_MN_QUERY_INTERFACE=8,IRP_MJ_PNP=27,
      STATUS_CONTINUE_COMPLETION=0,PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES=1,
      EventCategoryDeviceInterfaceChange=1,STATUS_PENDING=259,PASSIVE_LEVEL=0,POOL_FLAG_NON_PAGED=64,
      EVENT_CONTROL_CODE_ENABLE_PROVIDER=1,EVENT_CONTROL_CODE_CAPTURE_STATE=2 };
#include "../src/layout.h"
typedef struct { W_PORT dummy; } WDF_OBJECT_ATTRIBUTES;
static struct {
    int driver,dev,filters,locking,reg,provider;
    ULONGLONG tick;
    W_PORT port;
    PVOID context;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    EVT_WDF_DRIVER_DEVICE_ADD *add;
    EVT_WDF_DRIVER_UNLOAD *unload;
    EVT_WDFDEVICE_WDM_IRP_PREPROCESS *pre;
    PNPCALL callback;
} os;
static int errAlloc,errReg,errDriver;
static unsigned allocated,level;
static NTSTATUS reghost(PVOID,PNPCALL,PVOID,PVOID *);
static NTSTATUS inventory(const GUID *,PWSTR *);
static NTSTATUS dispatch(WDFDEVICE,PIRP);
static void publish(R1_RECORD *e);
#define KeInitializeSpinLock(x) (*(x)=0)
#define KeAcquireSpinLock(l,k) do{assert(!os.locking && !*(l));os.locking=*(l)=1;*(k)=0;}while(0)
#define KeReleaseSpinLock(l,k) do{assert(!(k) && *(l) && os.locking);os.locking=*(l)=0;}while(0)
#define IoGetCurrentIrpStackLocation(p) (&(p)->current)
#define IoGetNextIrpStackLocation(p) (&(p)->next)
#define IoCopyCurrentIrpStackLocationToNext(p) ((p)->next=(p)->current)
#define IoSkipCurrentIrpStackLocation(p) ((p)->skip=1)
#define IoSetCompletionRoutine(p,f,c,a,b,d) do{ (p)->ctx=(c); (p)->complete=(f); }while(0)
#define IoMarkIrpPending(p) ((p)->pending=1)
#define WdfFdoInitSetFilter(i) (++os.filters)
#define WdfDeviceInitAssignWdmIrpPreprocessCallback(i,f,j,m,n) (assert(*(m)==8 && (j)==27 && (n)==1),os.pre=(f),0)
#define WDF_PNPPOWER_EVENT_CALLBACKS_INIT(c) memset(c,0,sizeof(*(c)))
#define WdfDeviceInitSetPnpPowerEventCallbacks(i,c) (os.pnp=*(c))

#define WDF_NO_OBJECT_ATTRIBUTES NULL
#define WDF_NO_HANDLE NULL
#define WDF_DRIVER_CONFIG_INIT(c,f) ((c)->add=(f))
#define WdfDriverCreate(o,p,a,c,h) ((void)(o),(void)(p),os.add=(c)->add,os.unload=(c)->EvtDriverUnload,errDriver?-1:0)
#define WdfDeviceCreate(i,a,d) ((void)(i),(void)(a),*(d)=&os.dev,0)
#define WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(a,t) memset(a,0,sizeof(*(a)))
#define WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(t,f) static t *f(WDFDEVICE d){assert(d==&os.dev && sizeof(os.port)>=sizeof(t));return (t*)&os.port;}
#define WdfDriverWdmGetDriverObject(d) (d)
#define WdfDeviceGetDriver(d) (&os.driver)
#define WdfDeviceWdmDispatchPreprocessedIrp(d,p) dispatch(d,p)
#define IoRegisterPlugPlayNotification(e,f,i,d,cb,c,r) reghost(i,cb,c,r)
#define IoUnregisterPlugPlayNotificationEx(p) do{assert(!os.locking && os.reg && (p)==&os.reg);os.reg=0;os.callback=NULL;}while(0)
#define IoGetDeviceInterfaces(g,o,f,l) inventory(g,l)
#define ExFreePool(p) ((void)(p))
#define ExAllocatePool2(f,s,t) (errAlloc?NULL:(allocated++,calloc(1,s)))
#define ExFreePoolWithTag(p,t) do{assert(allocated>0);allocated--;free(p);}while(0)
#define KeGetCurrentIrql() (level)
#define KeQuerySystemTimePrecise(t) ((t)->QuadPart=(int64_t)(13000000000ull * 10000000ull+(++os.tick)))
#define KeQueryInterruptTimePrecise(p) (*(p)=os.tick,os.tick)
#define EtwRegister(g,cb,c,h) (assert((g)->Data1==0x23fbfcf1 && (cb)==R1Enable),errReg?-1:(os.provider=1,*(h)=77,0))
#define EtwUnregister(h) do{assert((h)==77 && os.provider);os.provider=0;}while(0)
#define EventDataDescCreate(d,addr,n) do{(d)->p=(addr);(d)->size=(n);}while(0)
#define EtwWrite(h,desc,id,n,d) do{assert(os.provider && (h)==77 && (desc)->Id==1 && (desc)->Version==1 && (d)->size==48 && (n)==1);publish((struct R1_RECORD_TAG *)(d)->p);}while(0)
