/* PC only. No live devices. Run the exact mux core against a private v3 bus. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
#include <wchar.h>
#include "wdfstub.h"
#include "../src/r1typec.c"
#include "../../rt54/src/route.h"
static void notify(int up){
    DEVICE_INTERFACE_CHANGE_NOTIFICATION n={0};
    n.Event=up?GUID_DEVICE_INTERFACE_ARRIVAL:GUID_DEVICE_INTERFACE_REMOVAL;
    os.host=up;
    assert(os.callback && !os.callback(&n,&os.dev));
}
static NTSTATUS registerHost(int flags,PVOID id,PNPCALL cb,PVOID ctx,PVOID *reg){
    assert(!os.locking && ctx==&os.dev && IsEqualGUID(id,&UsbHost));
    if(os.failReg)return -1;
    *reg=&os.reg;os.reg=1;os.callback=cb;
    if(os.host && (flags&1) && !os.insideSnapshot)notify(1);
    return 0;
}
static NTSTATUS IoGetDeviceInterfaces(const GUID *id,PDEVICE_OBJECT ob,unsigned flags,PWSTR *list){
    assert(!os.locking && !ob && !flags);
    if(IsEqualGUID(id,&UsbHost)){
        os.inventory++;
        if(os.failEnum)return -1;
        *list=os.host?L"Host\0":L"\0";
        if(os.insideSnapshot==2)notify(!os.host);
    }else{
        assert(IsEqualGUID(id,&Rt54));
        *list=os.duplicateTarget?L"X\0Y\0":L"RT54\0";
    }
    return 0;
}
typedef struct { Word type,idx,arg,len;Byte b[32]; } Input;
/* Synthetic scheduler controls, only in the host shim. 19/20 replay
 * the exact recorded Attention during target open or after submission. */
static Input injected;
static int pauseWork;
static void observe(Input *e);
static void inject(Word where){
    if(injected.type!=where)return;
    Input alertEvent=injected;
    injected.type=0;
    alertEvent.type=3;
    observe(&alertEvent);
}
static void duringOpen(void){inject(19);}
typedef struct {
    Route r;
    Byte regs[256];
    unsigned writes;
} Sim;
static void transfer(void *arg, Transfer *x) {
    Sim *s=arg;
    assert(x->reg<256);
    if(x->write){
        assert(x->reg==10 || x->reg==19);
        assert(x->phase==TRIAL || x->phase==RESTORE);
        s->writes++;
        s->regs[x->reg]=(Byte)x->data;
    }else x->data=s->regs[x->reg];
    x->status=0;x->bytes=2;
}
static Sim bus;
static Word idx;
static NTSTATUS sendReport(WDFIOTARGET target,unsigned code,WDF_MEMORY_DESCRIPTOR *out,ULONG_PTR *nr) {
    assert(os.open && !os.locking && target==&os.target);
    inject(20);
    unsigned cmd=(code>>2)&255;
    assert(code==(0x22e000u+4*cmd));
    assert(cmd==8 || (cmd>=3 && cmd<=6));
    assert(out->len==sizeof(Report));
    os.submits++;
    Sim *s=&bus;
    Report r={.version=3,.test=cmd};
    unsigned before=s->writes;
    RunRoute(s,transfer,&s->r,&r);
    assert(s->writes==before+2);
    if(cmd==LINK_RESTORE)assert(r.result==LINK_RESTORED && !s->r.active);
    else assert(r.result==LINK_READY && s->r.active);
    printf("%u %u %u %u %u\n",idx,cmd,s->regs[10],s->regs[19],r.count);
    R1_REPORT f;
    C_ASSERT(sizeof(f)==sizeof(r));
    memcpy(&f,&r,sizeof f);
    assert(R1ReportOK(&f,sizeof f,cmd));
    assert(!R1ReportOK(&f,sizeof f-1,cmd));
    f.x[f.count-1].data^=1;
    assert(!R1ReportOK(&f,sizeof f,cmd));
    memcpy(out->b,&r,sizeof r);
    *nr=sizeof r;
    return STATUS_SUCCESS;
}
static unsigned client,refs,alerts,accesses;
static int error;
static R1_TABLE q,*p;
static void addRef(PVOID arg){assert(arg==&refs && !os.locking);refs++;}
static void dropRef(PVOID arg){assert(arg==&refs && refs && !os.locking);refs--;}
static void alert(PVOID arg,SIZE_T count,PUCMTCPCI_PORT_CONTROLLER_ALERT_DATA a){
    assert(arg==&client && a && count==1 && !os.locking);alerts++;
}
static NTSTATUS accessReg(UCHAR r,UCHAR n,PUCHAR b,PULONG detail){
    assert(r && n && b && !os.locking);accesses++;*detail=(ULONG)error;
    return 0;
}
static NTSTATUS WdfDeviceWdmDispatchPreprocessedIrp(WDFDEVICE dev,PIRP irp){
    assert(dev==&os.dev && !os.locking);
    if(irp->skip){
        assert(!irp->complete && irp->current.Parameters.QueryInterface.Interface==&q.Header);
        return 123;
    }
    p=(R1_TABLE *)irp->next.Parameters.QueryInterface.Interface;
    assert(p && p!=&q && !refs && p->Alert!=alert && os.refs==1);
    assert(irp->next.Parameters.QueryInterface.InterfaceSpecificData==&client);
    if(os.status==0){
        p->Header=(INTERFACE){56,1,&refs,addRef,dropRef};
        p->Write=accessReg;p->Read=accessReg;
        addRef(&refs);
    }
    irp->IoStatus.Status=os.status;
    assert(!irp->complete(dev,irp,NULL));
    assert(irp->pending==irp->PendingReturned);
    return irp->IoStatus.Status;
}
static NTSTATUS query(unsigned mode,USHORT version,int pending){
    q=(R1_TABLE){.Alert=alert};
    struct IRP irp={0};
    irp.RequestorMode=(int)mode;
    irp.PendingReturned=pending;
    irp.current.Parameters.QueryInterface.InterfaceType=&R1BusId;
    irp.current.Parameters.QueryInterface.Version=version;
    irp.current.Parameters.QueryInterface.Size=sizeof q;
    irp.current.Parameters.QueryInterface.Interface=&q.Header;
    irp.current.Parameters.QueryInterface.InterfaceSpecificData=&client;
    return os.pre(&os.dev,&irp);
}
static void bind(void){
    assert(!query(0,1,1) && q.Alert==alert && q.Read!=accessReg && refs==1);
}
static void observe(Input *e){
    UCMTCPCI_PORT_CONTROLLER_ALERT_DATA a={.Size=sizeof a};
    UCMTCPCI_PORT_CONTROLLER_RECEIVE_BUFFER b;
    ULONG detail;
    unsigned old=alerts;
    switch(e->type){
    case 1:a.AlertType=1;a.CCStatus.AsUInt8=(UCHAR)e->arg;break;
    case 8:case 9:case 2:
        old=accesses;
        error=(e->type==9);
        assert(!(e->type==8?q.Read:q.Write)((UCHAR)e->arg,(UCHAR)e->len,e->b,&detail));
        assert(accesses==old+1 && detail==(ULONG)error);
        return;
    case 3:memcpy(&b,e->b,sizeof b);a.AlertType=3;a.ReceiveBuffer=&b;break;
    case 4:case 7:a.AlertType=4;break;
    case 5:notify((int)e->arg);return;
    case 6:case 99:q.Header.InterfaceDereference(q.Header.Context);if(e->type==6)bind();return;
    case 10:a.AlertType=5;break;
    case 11:assert(!os.pnp.EvtDeviceD0Exit(&os.dev,0));return;
    case 12:assert(!os.pnp.EvtDeviceD0Entry(&os.dev,0));return;
    case 17:assert(!pauseWork);pauseWork=1;return;
    case 18:assert(pauseWork);pauseWork=0;return;
    case 19:case 20:assert(!injected.type);injected=*e;return;
    case 13:os.duplicateTarget=1;return;
    case 14:os.failOpen=1;return;
    case 15:{
        /* A second valid client query must not inherit the original route. */
        R1_TABLE original=q;
        assert(query(0,1,0)==123 && os.refs==1);
        q=original;
        return;
    }
    case 16: /* Repeated power-down/cleanup before the caller drops its ref. */
        assert(!os.pnp.EvtDeviceD0Exit(&os.dev,0));
        os.pnp.EvtDeviceSelfManagedIoCleanup(&os.dev);
        assert(!os.reg && !os.open && !os.queued);
        return;
    default:assert(0);return;
    }
    p->Alert(&client,1,&a);
    assert(alerts==old+1);
}
static void boot(void){
    assert(!DriverEntry(&os.driver,NULL));
    assert(!os.add(&os.driver,&os.dev) && os.filters==1);
    assert(!os.pnp.EvtDeviceD0Entry(&os.dev,0));
    assert(!os.pnp.EvtDeviceSelfManagedIoInit(&os.dev));
}
static void end(void){
    assert(!os.pnp.EvtDeviceD0Exit(&os.dev,0));
    os.pnp.EvtDeviceSelfManagedIoCleanup(&os.dev);
    assert(!os.reg && !os.queued && !os.open && !os.refs && !Port.device);
}
int main(int argc,char **argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    if(argc==2 && !strcmp(argv[1],"reports")){
        unsigned count=0;
        R1_REPORT report;
        ULONG cmd;
        while(fread(&cmd,1,sizeof cmd,stdin)==sizeof cmd){
            assert(fread(&report,1,sizeof report,stdin)==sizeof report);
            assert(R1ReportOK(&report,sizeof report,cmd));
            ++count;
        }
        assert(!ferror(stdin) && count);
        printf("%u\n",count);
        return 0;
    }
    bus.regs[10]=1;bus.regs[34]=4;bus.regs[35]=0x23;
    Report preflight={0};
    RunProbe(&bus,transfer,&preflight);
    assert(preflight.result==READ_OK && !bus.writes);
    if(argc>1){
        int pass=0;
        if(!strcmp(argv[1],"inventory")){os.host=1;os.insideSnapshot=1;}
        if(!strcmp(argv[1],"race")){os.insideSnapshot=2;}
        if(!strcmp(argv[1],"enumfail"))os.failEnum=pass=1;
        if(!strcmp(argv[1],"regfail"))os.failReg=pass=1;
        if(!strcmp(argv[1],"workfail"))os.failWork=pass=1;
        boot();
        if(pass)assert(query(0,1,0)==123 && !os.refs);
        else{
            assert(Bus.m.host==1 && os.inventory==1);
            bind();
            q.Header.InterfaceDereference(q.Header.Context);
        }
        end();return 0;
    }
    boot();
    assert(query(1,1,0)==123 && query(0,2,0)==123 && !os.refs);
    os.status=-1;
    assert(query(0,1,0)==-1 && !os.refs);
    os.status=0;bind();
    Input e;
    while(fread(&e,1,sizeof e,stdin)==sizeof e) {
        assert(e.len<=sizeof e.b);
        idx=e.idx;
        observe(&e);
        if(!pauseWork)drainWork();
    }
    assert(!injected.type && !pauseWork);
    end();
    assert(!ferror(stdin) && !refs && !os.open && !os.locking && !Bus.pin);
    assert(!bus.r.active && bus.regs[10]==1 && bus.regs[19]==0);
    return 0;
}
