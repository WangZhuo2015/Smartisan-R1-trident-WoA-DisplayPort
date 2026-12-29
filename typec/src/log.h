/* Ring survives late ETW attachment. Only our own provider, no session
 * creation. A replay can overlap live delivery. Receiver de-duplicates on
 * (instance, seq) and reports gaps. No ETW call while holding Log.lock. */
#pragma once
#include "layout.h"
static const GUID Provider={0x23fbfcf1,0x0b8a,0x4035,{0xba,0x59,0x7b,0xb4,0x63,0x4c,0x01,0x72}};
static const EVENT_DESCRIPTOR RecordId={1,1,0,4,0,0,1};
static struct {
    KSPIN_LOCK lock;
    REGHANDLE handle;
    ULONGLONG instance;
    ULONG seq,enabled;
    R1_RECORD ring[R1_CAP];
} Log;
static KIRQL R1Lock(void){
    KIRQL old;
    KeAcquireSpinLock(&Log.lock,&old);
    return old;
}
static void R1Unlock(KIRQL old){KeReleaseSpinLock(&Log.lock,old);}
static ULONGLONG R1Utc(void){
    LARGE_INTEGER now;
    KeQuerySystemTimePrecise(&now);
    return (ULONGLONG)now.QuadPart;
}
static void R1WriteLog(REGHANDLE handle,R1_RECORD *e){
    if(!handle)return;
    EVENT_DATA_DESCRIPTOR payload;
    EventDataDescCreate(&payload,e,sizeof *e);
    EtwWrite(handle,&RecordId,NULL,1,&payload);
}
static REGHANDLE R1AppendLocked(R1_RECORD *e){
    ULONGLONG qpc;
    e->instance=Log.instance;
    e->utc100ns=R1Utc();
    e->ticks100ns=KeQueryInterruptTimePrecise(&qpc);
    e->seq=++Log.seq;
    Log.ring[(e->seq-1)%R1_CAP]=*e;
    return Log.enabled?Log.handle:0;
}
static ULONG R1Note(ULONG kind,ULONG value,ULONG detail,ULONG flags,ULONG ref){
    R1_RECORD e={0,0,0,0,kind,value,detail,flags,ref};
    KIRQL old=R1Lock();
    REGHANDLE handle=R1AppendLocked(&e);
    R1Unlock(old);
    R1WriteLog(handle,&e);
    return e.seq;
}
static ETWENABLECALLBACK R1Enable;
static VOID NTAPI R1Enable(LPCGUID source,ULONG code,UCHAR traceLevel,ULONGLONG any,
                            ULONGLONG all,PEVENT_FILTER_DESCRIPTOR filter,PVOID context){
    UNREFERENCED_PARAMETER(source);UNREFERENCED_PARAMETER(traceLevel);
    UNREFERENCED_PARAMETER(any);UNREFERENCED_PARAMETER(all);
    UNREFERENCED_PARAMETER(filter);UNREFERENCED_PARAMETER(context);
    KIRQL old=R1Lock();
    if(code!=EVENT_CONTROL_CODE_CAPTURE_STATE)Log.enabled=(code==EVENT_CONTROL_CODE_ENABLE_PROVIDER);
    REGHANDLE handle=Log.enabled?Log.handle:0;
    ULONG last=Log.seq;
    R1Unlock(old);
    if(!handle)return;
    ULONG count=last<R1_CAP?last:R1_CAP;
    for(ULONG i=0;i<count;i++){
        ULONG seq=last-count+1+i;
        old=R1Lock();
        R1_RECORD e=Log.ring[(seq-1)%R1_CAP];
        R1Unlock(old);
        if(e.seq==seq)R1WriteLog(handle,&e);
    }
}
static void R1Register(void){
    REGHANDLE handle=0;
    KeInitializeSpinLock(&Log.lock);
    Log.instance=R1Utc();
    /* Registration may invoke R1Enable before returning a handle. No
     * device exists yet. Preserve that enable for the first live event. */
    if(NT_SUCCESS(EtwRegister(&Provider,R1Enable,NULL,&handle))){
        KIRQL old=R1Lock();
        Log.handle=handle;
        R1Unlock(old);
    }
}
static void R1Unregister(void){
    KIRQL old=R1Lock();
    REGHANDLE handle=Log.handle;
    Log.handle=0;
    R1Unlock(old);
    if(handle)EtwUnregister(handle);
}
