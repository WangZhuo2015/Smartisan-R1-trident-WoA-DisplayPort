/* Fixed diagnostic schema. All fields are scalar. Never emit a pointer, a
 * device name or PD payload. "value" and "detail" are interpreted by kind. */
#pragma once
enum { W_ADD=1, W_ON, W_WATCH, W_HOST, W_QUERY, W_RESULT, W_SKIP, W_OFF, W_END };
enum { R1_CAP=64, R1_IN_OK=15, R1_OUT_OK=127 };
typedef struct R1_RECORD_TAG {
    ULONGLONG instance,utc100ns,ticks100ns;
    ULONG seq,kind,value,detail,flags,ref;
} R1_RECORD;
C_ASSERT(sizeof(R1_RECORD)==48);
typedef struct {
    PVOID registration;
    ULONG seen,present;
} W_PORT;
