using System;
using System.IO;
using System.ComponentModel;
using System.Collections.Concurrent;
using System.Runtime.InteropServices;
using System.Threading;

// Win64 EVENT_RECORD/LOGFILEW, evntcons.h and evntrace.h.
// Consume WPP from this lab session only. The same decoder can replay a saved ETL.
public sealed class LinkEvents : IDisposable {
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool GetSystemPowerStatus([Out] byte[] status);
    public static int Supply() {
        byte[] data=new byte[12];
        if(!GetSystemPowerStatus(data)) return -1;
        return data[0];
    }
    public sealed class Item {
        public long Time, Received, Port;
        public string Kind;
        public int Value, Extra;
    }
    delegate void TraceCallback(IntPtr record);
    [DllImport("advapi32.dll", ExactSpelling=true, SetLastError=true)]
    static extern ulong OpenTraceW(IntPtr spec);
    [DllImport("advapi32.dll", ExactSpelling=true)]
    static extern uint ProcessTrace(ref ulong handle, uint count, IntPtr start, IntPtr end);
    [DllImport("advapi32.dll", ExactSpelling=true)]
    static extern uint CloseTrace(ulong handle);
    readonly Guid cc=new Guid("ad4cadc7-7fb8-3575-8e7e-67861a658655");
    readonly Guid tx=new Guid("9ce1d0b7-d928-3cb2-f221-8fda5cc475a8");
    readonly Guid rx=new Guid("cfc2d0ea-fef3-30ad-7284-c1f16db82dbe");
    readonly Guid hpd=new Guid("b5105a09-aecb-3660-05c0-dc40cc2fcd7f");
    readonly Guid aux=new Guid("48dd0b58-c6c4-3827-ea02-fac02b9ce15d");
    readonly ConcurrentQueue<Item> items=new ConcurrentQueue<Item>();
    readonly TraceCallback callback;
    readonly Thread worker;
    IntPtr config, name;
    ulong handle;
    public uint ProcessStatus=UInt32.MaxValue;
    public int Errors, Count;
    public bool Finished { get {return worker!=null && !worker.IsAlive;} }
    void Decode(IntPtr r) {
        try {
            Count++;
            if((Marshal.ReadInt16(r,4)&8)==0) return;
            Guid g=(Guid)Marshal.PtrToStructure(IntPtr.Add(r,24),typeof(Guid));
            int id=(ushort)Marshal.ReadInt16(r,40);
            int n=(ushort)Marshal.ReadInt16(r,86);
            IntPtr p=Marshal.ReadIntPtr(r,96);
            if(n<8 || p==IntPtr.Zero) return;
            string kind=null;
            int val=0, extra=0;
            if(g==cc && id==27 && n>=19) {
                kind="cc";val=Marshal.ReadByte(p,8);
            } else if(((g==tx && id==72)||(g==rx && id==27)) && n==64 && Marshal.ReadInt32(p,8)==15) {
                int len=Marshal.ReadInt32(p,32);
                uint vdm=unchecked((uint)Marshal.ReadInt32(p,36));
                if(len<1 || len>7 || (vdm&0xffff8000u)!=0xff018000u) return;
                int command=(int)(vdm&31);
                int reply=(int)((vdm>>6)&3);
                extra=(int)((vdm>>8)&7);
                if(g==tx && reply==0 && command==17 && len==2) {
                    kind="configure";val=Marshal.ReadInt32(p,40);
                } else if(g==rx && command==17) {
                    kind="reply";val=reply;
                } else if(g==rx && command==4) {
                    kind="enter";val=reply;
                } else if(g==rx && command==5) {
                    kind="exit";val=reply;
                } else if(g==rx && (command==6 || command==16) && len>=2) {
                    kind=command==6?"attention":"status";val=Marshal.ReadInt32(p,40);
                }
            } else if(g==hpd && id==248 && n==16) {
                kind="hpd"; val=Marshal.ReadInt32(p,8);extra=Marshal.ReadInt32(p,12);
            } else if(g==aux && (id==10 || id==15) && n==8) {
                kind=id==10?"aux-error":"wake-failed";val=Marshal.ReadInt32(p,4);extra=Marshal.ReadInt32(p);
            }
            if(kind!=null) items.Enqueue(new Item{Time=Marshal.ReadInt64(r,16),
                Received=DateTime.UtcNow.ToFileTimeUtc(),Port=g==aux?0:Marshal.ReadInt64(p),Kind=kind,Value=val,Extra=extra});
        } catch(Exception){Interlocked.Increment(ref Errors);}
    }
    public LinkEvents(string sessionOrPath,bool live) {
        if(IntPtr.Size!=8) throw new PlatformNotSupportedException("Win64 only");
        if(live && !System.Text.RegularExpressions.Regex.IsMatch(sessionOrPath,@"^R1Dp-DP[0-9]+-[0-9a-f]{8}$"))
            throw new ArgumentException("Unrecognized R1 trace name");
        callback=Decode;
        config=Marshal.AllocHGlobal(448);
        Marshal.Copy(new byte[448],0,config,448);
        name=Marshal.StringToHGlobalUni(sessionOrPath);
        Marshal.WriteIntPtr(config,live?8:0,name);
        Marshal.WriteInt32(config,28,0x10001000 | (live?0x100:0));
        Marshal.WriteIntPtr(config,424,Marshal.GetFunctionPointerForDelegate(callback));
        handle=OpenTraceW(config);
        if(handle==UInt64.MaxValue) {
            int err=Marshal.GetLastWin32Error(); ReleaseBuffers();
            throw new Win32Exception(err);
        }
        worker=new Thread(delegate(){
            ulong h=handle;
            ProcessStatus=ProcessTrace(ref h,1,IntPtr.Zero,IntPtr.Zero);
            GC.KeepAlive(callback);
        });
        worker.IsBackground=true;
        worker.Start();
    }
    public Item Next() {
        Item i;
        return items.TryDequeue(out i)?i:null;
    }
    public bool Wait(int ms){return worker.Join(ms);}
    void ReleaseBuffers(){
        Marshal.FreeHGlobal(config);Marshal.FreeHGlobal(name);
        config=IntPtr.Zero;
    }
    public void Dispose() {
        if(config==IntPtr.Zero) return;
        uint rc=CloseTrace(handle);
        if(!worker.Join(5000)) throw new TimeoutException("Trace close "+rc);
        ReleaseBuffers();
        GC.KeepAlive(callback);
    }
}
