#include <ntddk.h>
/* Private, self-referencing KMDF context descriptor. Clang emits it as const. */
#define WDF_TYPE_DEFAULT_SECTION_NAME ".rdata$rt54"
#include <wdf.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>
#include <spb.h>
#include "route.h"

static const GUID InterfaceId =
    {0x77c51374,0xa460,0x4172,{0xab,0x33,0xaa,0x71,0x5a,0x82,0x95,0x44}};
#define R1_SNAPSHOT CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define R1_TEST     CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
C_ASSERT(sizeof(Report) == (7 + 6 * 14) * 4);

typedef struct {
    ULONG low, high;
    BOOLEAN valid;
    WDFIOTARGET target;
    WDFWAITLOCK guard;
    Route route;
    /* Nonpaged storage, private to the one sequential power-managed queue. */
    SPB_TRANSFER_LIST_AND_ENTRIES(2) seq;
    UCHAR buffer[2];
} R1_DEVICE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(R1_DEVICE, R1Context)
typedef struct { BOOLEAN closing; } R1_FILE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(R1_FILE, R1File)
EVT_WDF_FILE_CLEANUP R1Cleanup;
EVT_WDF_DEVICE_D0_EXIT R1D0Exit;
DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD R1Add;
EVT_WDF_DEVICE_PREPARE_HARDWARE R1Prepare;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL R1Control;

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, R1Add);
    return WdfDriverCreate(driver, path, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

NTSTATUS R1Add(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDFDEVICE device;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDF_IO_QUEUE_CONFIG queue;
    NTSTATUS status;
    WDF_PNPPOWER_EVENT_CALLBACKS callbacks;
    WDF_FILEOBJECT_CONFIG files;
    UNREFERENCED_PARAMETER(driver);
    WdfDeviceInitSetDeviceType(init, FILE_DEVICE_UNKNOWN);
    WdfDeviceInitSetExclusive(init, TRUE);
    WdfDeviceInitSetCharacteristics(init, FILE_DEVICE_SECURE_OPEN, FALSE);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&callbacks);
    callbacks.EvtDevicePrepareHardware = R1Prepare;
    callbacks.EvtDeviceD0Exit = R1D0Exit;
    WDF_FILEOBJECT_CONFIG_INIT(&files, NULL, NULL, R1Cleanup);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, R1_FILE);
    attributes.ExecutionLevel = WdfExecutionLevelPassive;
    attributes.SynchronizationScope = WdfSynchronizationScopeNone;
    WdfDeviceInitSetFileObjectConfig(init, &files, &attributes);
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &callbacks);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attributes, R1_DEVICE);
    attributes.ExecutionLevel = WdfExecutionLevelPassive;
    status = WdfDeviceCreate(&init, &attributes, &device);
    if (!NT_SUCCESS(status)) return status;
    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.ParentObject = device;
    status = WdfWaitLockCreate(&attributes, &R1Context(device)->guard);
    if (!NT_SUCCESS(status)) return status;
    status = WdfDeviceCreateDeviceInterface(device, &InterfaceId, NULL);
    if (!NT_SUCCESS(status)) return status;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.PowerManaged = WdfTrue;
    queue.EvtIoDeviceControl = R1Control;
    return WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
}

NTSTATUS R1Prepare(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST resources)
{
    R1_DEVICE *ctx = R1Context(device);
    ULONG i, n = WdfCmResourceListGetCount(resources);
    UNREFERENCED_PARAMETER(raw);
    ctx->valid = FALSE;
    for (i = 0; i < n; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(resources, i);
        if (!d) return STATUS_DEVICE_CONFIGURATION_ERROR;
        if (d->Type != CmResourceTypeConnection) continue;
        if (ctx->valid || d->u.Connection.Class != CM_RESOURCE_CONNECTION_CLASS_SERIAL ||
            d->u.Connection.Type != CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        ctx->low = d->u.Connection.IdLowPart;
        ctx->high = d->u.Connection.IdHighPart;
        ctx->valid = TRUE;
    }
    return ctx->valid ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static NTSTATUS OpenConnection(WDFDEVICE device, R1_DEVICE *ctx)
{
    DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_CONNECTION_PATH_CHARS);
    WDF_IO_TARGET_OPEN_PARAMS open;
    NTSTATUS status = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, ctx->low, ctx->high);
    if (!NT_SUCCESS(status)) return status;
    status = WdfIoTargetCreate(device, WDF_NO_OBJECT_ATTRIBUTES, &ctx->target);
    if (!NT_SUCCESS(status)) return status;
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&open, &path, GENERIC_READ | GENERIC_WRITE);
    open.ShareAccess = 0;
    status = WdfIoTargetOpen(ctx->target, &open);
    if (!NT_SUCCESS(status)) {
        WdfObjectDelete(ctx->target);
        ctx->target = NULL;
    }
    return status;
}

static void TransferByte(void *bus, Transfer *x)
{
    R1_DEVICE *ctx = bus;
    WDF_MEMORY_DESCRIPTOR memory;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG_PTR count = 0;
    NTSTATUS status;
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&options, WDF_REL_TIMEOUT_IN_SEC(2));
    ctx->buffer[0] = (UCHAR)x->reg;
    ctx->buffer[1] = (UCHAR)x->data;
    if (x->write) {
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&memory, ctx->buffer, sizeof(ctx->buffer));
        status = WdfIoTargetSendWriteSynchronously(ctx->target, NULL, &memory, NULL, &options, &count);
    } else {
        PSPB_TRANSFER_LIST list = &ctx->seq.List;
        SPB_TRANSFER_LIST_INIT(list, 2);
        list->Transfers[0] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(
            SpbTransferDirectionToDevice, 0, &ctx->buffer[0], 1);
        list->Transfers[1] = SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE(
            SpbTransferDirectionFromDevice, 0, &ctx->buffer[1], 1);
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&memory, &ctx->seq, sizeof(ctx->seq));
        status = WdfIoTargetSendIoctlSynchronously(ctx->target, NULL,
            IOCTL_SPB_EXECUTE_SEQUENCE, &memory, NULL, &options, &count);
        x->data = ctx->buffer[1];
    }
    x->status = (Word)status;
    x->bytes = (Word)count;
}

static void CloseBus(R1_DEVICE *ctx)
{
    if (ctx->target) {
        WdfIoTargetClose(ctx->target);
        WdfObjectDelete(ctx->target);
        ctx->target = NULL;
    }
}

/* Normal rollback is an explicit IOCTL with a report. Also cover abrupt process
 * exit or suspension while the caller owns the route. No controller restart. */
static void ReleaseRoute(R1_DEVICE *ctx)
{
    if (ctx->route.active && ctx->target) {
        Report temp;
        RtlZeroMemory(&temp,sizeof(temp));
        RestoreRoute(ctx,TransferByte,&ctx->route,&temp,0);
        ctx->route.active=0;
    }
    CloseBus(ctx);
}

void R1Cleanup(WDFFILEOBJECT file)
{
    R1_DEVICE *ctx=R1Context(WdfFileObjectGetDevice(file));
    WdfWaitLockAcquire(ctx->guard,NULL);
    R1File(file)->closing=TRUE;
    ReleaseRoute(ctx);
    WdfWaitLockRelease(ctx->guard);
}

NTSTATUS R1D0Exit(WDFDEVICE device, WDF_POWER_DEVICE_STATE to)
{
    R1_DEVICE *ctx=R1Context(device);
    UNREFERENCED_PARAMETER(to);
    WdfWaitLockAcquire(ctx->guard,NULL);
    ReleaseRoute(ctx);
    WdfWaitLockRelease(ctx->guard);
    return STATUS_SUCCESS;
}

void R1Control(WDFQUEUE queue, WDFREQUEST request, size_t outLen, size_t inLen, ULONG code)
{
    WDFDEVICE device = WdfIoQueueGetDevice(queue);
    WDFFILEOBJECT file = WdfRequestGetFileObject(request);
    R1_DEVICE *ctx = R1Context(device);
    Report *r;
    NTSTATUS status;
    Word cmd=(code>>2)&0xffu;
    if (!file || cmd==0 || cmd>LINK_RESTORE ||
        code!=CTL_CODE(FILE_DEVICE_UNKNOWN,0x800u+cmd,METHOD_BUFFERED,FILE_READ_ACCESS|FILE_WRITE_ACCESS) ||
        inLen || outLen!=sizeof(*r)) {
        WdfRequestComplete(request, STATUS_INVALID_PARAMETER);
        return;
    }
    status = WdfRequestRetrieveOutputBuffer(request, sizeof(*r), (PVOID *)&r, NULL);
    if (!NT_SUCCESS(status)) {
        WdfRequestComplete(request, status);
        return;
    }
    WdfWaitLockAcquire(ctx->guard,NULL);
    if (!ctx->valid || R1File(file)->closing) {
        WdfWaitLockRelease(ctx->guard);
        WdfRequestComplete(request, STATUS_DEVICE_NOT_READY);
        return;
    }
    RtlZeroMemory(r, sizeof(*r));
    r->version = cmd<DP4_CC1 ? 2u : 3u;
    r->test = cmd<DP4_CC1 ? (Word)(code==R1_TEST) : cmd;
    r->low = ctx->low;
    r->high = ctx->high;
    r->result = OPEN_FAILED;
    if (ctx->route.active && cmd<DP4_CC1) {
        r->result=LINK_BUSY;
    } else if (!ctx->route.active && cmd>=LINK_STATUS) {
        r->result=LINK_IDLE;
    } else {
        status = ctx->target ? STATUS_SUCCESS : OpenConnection(device,ctx);
        r->openStatus = (Word)status;
        if (NT_SUCCESS(status)) {
            if (cmd<DP4_CC1) RunProbe(ctx,TransferByte,r);
            else RunRoute(ctx,TransferByte,&ctx->route,r);
            if (!ctx->route.active) CloseBus(ctx);
        }
    }
    WdfWaitLockRelease(ctx->guard);
    WdfRequestCompleteWithInformation(request, STATUS_SUCCESS, sizeof(*r));
}
