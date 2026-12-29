/* Host-side ABI stand-ins. Kernel build uses only the real WDK. */
#pragma once
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <stdio.h>
typedef void VOID, *PVOID;
typedef unsigned char UCHAR,*PUCHAR;
typedef unsigned short USHORT;
typedef uint32_t ULONG,*PULONG;
typedef int32_t NTSTATUS;
typedef size_t SIZE_T;
typedef unsigned KIRQL;
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xc00000a3u)
#define NT_SUCCESS(s) ((s)>=0)
#define NTAPI
#define C_ASSERT(x) _Static_assert(x,#x)
#define FIELD_OFFSET(a,b) offsetof(a,b)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
typedef struct {
    USHORT Size,Version;
    PVOID Context;
    void (*InterfaceReference)(PVOID);
    void (*InterfaceDereference)(PVOID);
} INTERFACE;
typedef struct { UCHAR ReceiveByteCount,more[31]; } UCMTCPCI_PORT_CONTROLLER_RECEIVE_BUFFER;
enum {
    UcmTcpciPortControllerAlertCCStatus=1,
    UcmTcpciPortControllerAlertReceiveSOPMessageStatus=3,
    UcmTcpciPortControllerAlertReceivedHardReset=4,
    UcmTcpciPortControllerAlertTransmitSOPMessageFailed=5,
    UcmTcpciPortControllerAlertTransmitSOPMessageDiscarded=6,
    UcmTcpciPortControllerAlertTransmitSOPMessageSuccessful=7,
    UcmTcpciPortControllerAlertFault=10,
    UcmTcpciPortControllerAlertRxBufferOverflow=11
};
typedef struct {
    ULONG Size,AlertType;
    union {
        struct { UCHAR AsUInt8; } CCStatus;
        UCMTCPCI_PORT_CONTROLLER_RECEIVE_BUFFER *ReceiveBuffer;
    };
} UCMTCPCI_PORT_CONTROLLER_ALERT_DATA,*PUCMTCPCI_PORT_CONTROLLER_ALERT_DATA;
typedef struct { ULONG Data1; USHORT Data2,Data3; UCHAR Data4[8]; } GUID;
#define IsEqualGUID(a,b) (memcmp((a),(b),sizeof(GUID))==0)
