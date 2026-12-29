/* PC integration test. This private, in-process ETW session can collect
 * only this process's synthetic test events. No kernel or R1 session. */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <evntrace.h>
#include <evntprov.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <io.h>
#include <assert.h>
#pragma comment(lib,"advapi32.lib")
C_ASSERT(sizeof(TRACE_LOGFILE_HEADER)==280);
C_ASSERT(offsetof(TRACE_LOGFILE_HEADER,EventsLost)==48);
C_ASSERT(offsetof(TRACE_LOGFILE_HEADER,BuffersLost)==276);
C_ASSERT(offsetof(EVENT_TRACE_LOGFILEW,EventRecordCallback)==424);
/* Compile the same log code against Win32's private provider API. The
 * actual Windows enable callback is the sole source of events in late mode. */
typedef VOID NTAPI ETWENABLECALLBACK(LPCGUID,ULONG,UCHAR,ULONGLONG,ULONGLONG,PEVENT_FILTER_DESCRIPTOR,PVOID);
#define KSPIN_LOCK SRWLOCK
typedef unsigned KIRQL;
static ULONGLONG sampleUtc,sampleClock;
static LONG emitted;
#define KeInitializeSpinLock(p) InitializeSRWLock(p)
#define KeAcquireSpinLock(p,v) do{AcquireSRWLockExclusive(p);*(v)=0;}while(0)
#define KeReleaseSpinLock(p,v) do{assert(!(v));ReleaseSRWLockExclusive(p);}while(0)
#define KeQuerySystemTimePrecise(p) ((p)->QuadPart=(LONGLONG)sampleUtc)
#define KeQueryInterruptTimePrecise(p) (*(p)=0,sampleClock)
#define NT_SUCCESS(s) ((s)>=0)
#define EtwRegister(g,c,u,p) (EventRegister(g,c,u,p)?-1:0)
#define EtwUnregister(h) EventUnregister(h)
#define EtwWrite(h,d,a,n,p) do{assert(!EventWrite(h,d,n,p));InterlockedIncrement(&emitted);}while(0)
#include "../src/log.h"
typedef struct {
    EVENT_TRACE_PROPERTIES props;
    WCHAR name[80];
    WCHAR file[1024];
} Props;
int wmain(int argc,WCHAR **argv){
    int late=argc==3 && !wcscmp(argv[2],L"late");
    if((argc!=2 && !late) || GetFileAttributesW(argv[1])!=INVALID_FILE_ATTRIBUTES)return 2;
    _setmode(_fileno(stdin),_O_BINARY);
    Props session={0};
    EVENT_TRACE_PROPERTIES *p=&session.props;
    p->Wnode.BufferSize=sizeof session;
    p->Wnode.ClientContext=1;
    p->Wnode.Flags=WNODE_FLAG_TRACED_GUID;
    p->Wnode.Guid=Provider;
    p->LogFileMode=EVENT_TRACE_PRIVATE_LOGGER_MODE | EVENT_TRACE_PRIVATE_IN_PROC | EVENT_TRACE_FILE_MODE_SEQUENTIAL;
    p->LogFileNameOffset=offsetof(Props,file);
    p->LoggerNameOffset=offsetof(Props,name);
    if(wcscpy_s(session.file,1024,argv[1]))return 3;
    WCHAR name[]=L"R1Watch-PC-Fixture";
    TRACEHANDLE log=0;
    R1_RECORD first={0};
    if(late){
        if(fread(&first,sizeof first,1,stdin)!=1)return 4;
        sampleUtc=first.instance;
    }
    R1Register();
    if(!Log.handle)return 4;
    if(late){
        do{
            sampleUtc=first.utc100ns;
            sampleClock=first.ticks100ns;
            assert(first.seq==R1Note(first.kind,first.value,first.detail,first.flags,first.ref));
        }while(fread(&first,sizeof first,1,stdin)==1);
        assert(emitted==0 && Log.seq==5);
    }
    ULONG rc=StartTraceW(&log,name,p);
    if(rc){
        fprintf(stderr,"StartTrace failed %lu\n",rc);
        R1Unregister();return 5;
    }
    rc=EnableTraceEx2(log,&Provider,EVENT_CONTROL_CODE_ENABLE_PROVIDER,TRACE_LEVEL_VERBOSE,1,0,2000,NULL);
    unsigned count=0;
    if(late)count=(unsigned)emitted;
    else if(!rc && EventEnabled(Log.handle,&RecordId)){
        unsigned char data[48];
        size_t n;
        while((n=fread(data,1,sizeof data,stdin))>0){
            if(n!=sizeof data){rc=ERROR_BAD_LENGTH;break;}
            EVENT_DATA_DESCRIPTOR payload;
            EventDataDescCreate(&payload,data,(ULONG)n);
            rc=EventWrite(Log.handle,&RecordId,1,&payload);
            if(rc)break;
            ++count;
        }
    }
    ULONG stop=ControlTraceW(log,name,p,EVENT_TRACE_CONTROL_STOP);
    R1Unregister();
    printf("PC private ETW records=%u status=%lu stop=%lu lost=%lu\n",count,rc,stop,p->EventsLost);
    return rc || stop || !count || p->EventsLost || ferror(stdin);
}
