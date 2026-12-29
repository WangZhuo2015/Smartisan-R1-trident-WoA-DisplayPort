/* A fake kernel, with adversarial ordering, never loads a driver. */
#include "wdfstub.h"
#include "../src/r1watch.c"
static unsigned emitted,client,callbackCount,dispatches;
static int errHost,errInventory,preexisting,interruptInventory,captureOnWrite;
static int fixture;
static R1_RECORD last;
static R1_TABLE q;
static struct IRP irp;
static const GUID Other={1,2,3,{4}};
static void reference(PVOID p){(void)p;callbackCount++;}
static void marker(void){callbackCount++;}
static void publish(R1_RECORD *e){
    assert(!os.locking);
    emitted++;
    last=*e;
    if(fixture)assert(fwrite(e,sizeof *e,1,stdout)==1);
    if(captureOnWrite){captureOnWrite=0;R1Note(W_WATCH,0,1,0,0);}
}
static void host(unsigned present){
    DEVICE_INTERFACE_CHANGE_NOTIFICATION n={0};
    n.Event=present?GUID_DEVICE_INTERFACE_ARRIVAL:GUID_DEVICE_INTERFACE_REMOVAL;
    assert(os.callback && !os.callback(&n,os.context));
}
static NTSTATUS reghost(PVOID guid,PNPCALL cb,PVOID context,PVOID *r){
    assert(!os.locking && IsEqualGUID(guid,&UsbHost));
    if(errHost)return -1;
    os.callback=cb;os.context=context;*r=&os.reg;os.reg=1;return 0;
}
static NTSTATUS inventory(const GUID *guid,PWSTR *list){
    assert(!os.locking && IsEqualGUID(guid,&UsbHost));
    if(errInventory)return -2;
    *list=preexisting==2?L"Host\0HostB\0":preexisting?L"Host\0":L"\0";
    if(interruptInventory)host(1);
    return 0;
}
static NTSTATUS dispatch(WDFDEVICE d,PIRP p){
    assert(!os.locking && d==&os.dev);
    ++dispatches;
    /* The outgoing request is byte identical, including the actual table. */
    if(p->skip)assert(!p->complete);
    else assert(p->complete && !memcmp(&p->current,&p->next,sizeof(p->next)));
    return STATUS_PENDING;
}
static void init(struct IRP *p){
    *p=(struct IRP){0};q=(R1_TABLE){.Alert=marker};
    p->current.Parameters.QueryInterface.InterfaceType=&R1BusId;
    p->current.Parameters.QueryInterface.Version=1;
    p->current.Parameters.QueryInterface.Size=56;
    p->current.Parameters.QueryInterface.Interface=&q.Header;
    p->current.Parameters.QueryInterface.InterfaceSpecificData=&client;
}
static void send(struct IRP *p){
    unsigned n=dispatches;
    R1_TABLE orig=q;
    IO_STACK_LOCATION old=p->current;
    assert(os.pre(&os.dev,p)==STATUS_PENDING && dispatches==n+1);
    assert(!memcmp(&old,&p->current,sizeof(old)) && !memcmp(&orig,&q,sizeof(q)));
}
static void complete(struct IRP *p,int status,int pending){
    R1_TABLE orig=q;
    p->IoStatus.Status=status;p->PendingReturned=pending;
    assert(!p->complete(&os.dev,p,p->ctx));
    assert(p->IoStatus.Status==status && p->pending==pending);
    assert(!memcmp(&orig,&q,sizeof q) && !callbackCount);
}
static void enable(unsigned code){
    R1Enable(NULL,code,5,~(ULONGLONG)0,0,NULL,NULL);
}
static void begin(void){
    assert(!DriverEntry(&os.driver,NULL));
    assert(!os.add(&os.driver,&os.dev) && os.filters==1);
    assert(!os.pnp.EvtDeviceD0Entry(&os.dev,3));
}
static void end(void){
    assert(!os.pnp.EvtDeviceD0Exit(&os.dev,3));
    os.pnp.EvtDeviceSelfManagedIoCleanup(&os.dev);
    os.unload(&os.driver);
    assert(!os.reg && !os.provider && !allocated && !os.locking);
}
static void answer(void){
    q.Header=(INTERFACE){56,1,&client,reference,reference};
    q.Read=q.Write=marker;
}
int main(int argc,char **argv){
    fixture=argc>1 && !strncmp(argv[1],"fixture",7);
#ifdef _WIN32
    if(fixture)_setmode(_fileno(stdout),_O_BINARY);
#endif
    if(argc>1 && !strcmp(argv[1],"driver-fail")){
        errDriver=1;assert(DriverEntry(&os.driver,NULL)<0 && !os.provider);return 0;
    }
    if(argc>1 && !strcmp(argv[1],"provider-fail"))errReg=1;
    if(argc>1 && !strcmp(argv[1],"host-fail"))errHost=1;
    if(argc>1 && !strcmp(argv[1],"inventory-fail"))errInventory=1;
    if(argc>1 && !strcmp(argv[1],"old-host"))preexisting=1;
    if(argc>1 && !strcmp(argv[1],"host-race"))interruptInventory=1;
    if(fixture && !strcmp(argv[1],"fixture-multiple"))preexisting=2;
    begin();
    if(fixture && !strcmp(argv[1],"fixture-early")){
        init(&irp);send(&irp);answer();complete(&irp,0,1);
        assert(!os.pnp.EvtDeviceSelfManagedIoInit(&os.dev));
        enable(1);end();return ferror(stdout);
    }
    assert(!os.pnp.EvtDeviceSelfManagedIoInit(&os.dev));
    assert(!emitted);
    init(&irp);send(&irp);assert(allocated==1);
    if(fixture && !strcmp(argv[1],"fixture-cross")){
        assert(!os.pnp.EvtDeviceD0Exit(&os.dev,3));
        assert(!os.pnp.EvtDeviceD0Entry(&os.dev,3));
        answer();complete(&irp,0,1);
        enable(1);end();return ferror(stdout);
    }
    answer();complete(&irp,0,1);
    assert(!emitted && !allocated);
    enable(1);
    if(errReg){assert(!emitted);end();return 0;}
    assert(last.kind==W_RESULT && last.flags==R1_OUT_OK && last.ref+1==last.seq);
    if(errHost||errInventory||preexisting||interruptInventory){
        assert(last.ref>2);
        R1_RECORD e=Log.ring[(last.ref-2)%R1_CAP];
        assert(e.kind==W_WATCH && e.value==(ULONG)(errHost?-1:errInventory?-2:0));
        if(!errHost && !errInventory)assert(e.detail==(ULONG)(preexisting||interruptInventory));
        if(preexisting==2)assert(e.flags==8);
        end();return 0;
    }
    if(fixture){
        enable(2);host(1);host(0);
        init(&irp);send(&irp);answer();complete(&irp,0,0);
        end();return ferror(stdout);
    }
    host(1);assert(last.kind==W_HOST && last.value==1);
    host(0);assert(last.kind==W_HOST && last.value==0);
    init(&irp);irp.RequestorMode=1;send(&irp);assert(irp.skip);
    init(&irp);irp.current.Parameters.QueryInterface.InterfaceType=&Other;
    send(&irp);assert(irp.skip);
    init(&irp);irp.current.Parameters.QueryInterface.InterfaceType=NULL;
    send(&irp);assert(irp.skip);
    init(&irp);irp.current.Parameters.QueryInterface.Version=2;
    send(&irp);assert(irp.skip && last.kind==W_SKIP);
    init(&irp);irp.current.Parameters.QueryInterface.Size=31;
    send(&irp);assert(irp.skip && last.kind==W_SKIP);
    init(&irp);irp.current.Parameters.QueryInterface.Interface=NULL;
    send(&irp);assert(irp.skip);
    init(&irp);errAlloc=1;send(&irp);errAlloc=0;assert(irp.skip && !allocated);
    init(&irp);send(&irp);complete(&irp,-10,0);
    assert(last.kind==W_RESULT && last.flags==0 && last.value==(ULONG)-10);
    init(&irp);send(&irp);answer();level=2;complete(&irp,0,1);level=0;
    assert(last.kind==W_RESULT && !last.flags);
    init(&irp);send(&irp);answer();q.Header.Size=32;complete(&irp,0,0);
    assert(last.kind==W_RESULT && last.flags!=R1_OUT_OK);
    init(&irp);q.Write=marker;send(&irp);assert(last.kind==W_QUERY && last.flags!=R1_IN_OK);
    answer();complete(&irp,0,0);
    struct IRP second;init(&irp);send(&irp);ULONG first=last.seq;
    R1_TABLE other={.Alert=marker};init(&second);
    second.current.Parameters.QueryInterface.Interface=&other.Header;
    send(&second);ULONG next=last.seq;answer();other=q;
    complete(&second,0,1);assert(last.ref==next && allocated==1);
    complete(&irp,0,0);assert(last.ref==first && !allocated);
    enable(0);unsigned before=emitted;
    for(unsigned i=0;i<2*R1_CAP+1;i++)host(i&1);
    assert(before==emitted);enable(1);assert(emitted-before==R1_CAP && last.seq==Log.seq);
    captureOnWrite=1;enable(2);assert(!captureOnWrite);
    assert(!callbackCount && !os.locking);
    end();
    printf("PASS passthrough unchanged, pending/errors, no client calls, concurrency, ring wrap/late enable, cleanup (%u dispatches)\n",dispatches);
    return 0;
}
