using System;
using System.IO;
using System.Runtime.InteropServices;
using System.ComponentModel;
using System.Threading;
using Microsoft.Win32.SafeHandles;

public sealed class RouteClient : IDisposable {
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,ExactSpelling=true,SetLastError=true)]
    static extern SafeFileHandle CreateFileW(string path,uint access,uint share,IntPtr security,uint type,uint flags,IntPtr template);
    [DllImport("kernel32.dll",SetLastError=true,ExactSpelling=true)]
    static extern bool DeviceIoControl(SafeFileHandle h,uint code,IntPtr input,int inputSize,
         [Out] byte[] output,int outputSize,out uint bytes,IntPtr overlapped);
    [DllImport("kernel32.dll",ExactSpelling=true)]
    static extern void GetSystemTimePreciseAsFileTime(out long now);
    readonly SafeFileHandle handle;
    readonly BinaryWriter operations;
    readonly StreamWriter events;
    readonly string dir;
    // Resource Hub connection IDs come from this start's translated ACPI
    // resources. Only the verified RT54 handle supplies the ID, never a caller.
    ulong? connection;
    public static long Now(){long n; GetSystemTimePreciseAsFileTime(out n);return n;}
    public RouteClient(string path,string destination){
        dir=destination;
        handle=CreateFileW(path,0xc0000000,0,IntPtr.Zero,3,0,IntPtr.Zero);
        if(handle.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
        try{
            operations=new BinaryWriter(new FileStream(Path.Combine(dir,"route.bin"), FileMode.CreateNew, FileAccess.Write,FileShare.Read));
            events=new StreamWriter(Path.Combine(dir,"events.csv"),false,System.Text.Encoding.ASCII);
            events.AutoFlush=true;
            events.WriteLine("source,arrival,kind,value,extra");
        } catch {Dispose();throw;}
    }
    uint[] Command(int cmd) {
        byte[] data=new byte[364];
        uint n;
        long begin=Now();
        bool ok=DeviceIoControl(handle,0x22e000u+(uint)(cmd<<2),IntPtr.Zero,0,data,data.Length,out n,IntPtr.Zero);
        int err=Marshal.GetLastWin32Error();
        long end=Now();
        operations.Write(begin);operations.Write(end);operations.Write(cmd);operations.Write(ok?0:err);
        operations.Write(n);operations.Write(data);
        operations.Flush();
        if(!ok) throw new Win32Exception(err);
        uint[] words=new uint[91];
        Buffer.BlockCopy(data,0,words,0,data.Length);
        if(n!=364 || words[0]!=(cmd==1?2u:3u) || words[1]!=(cmd==1?0u:(uint)cmd) ||
           words[4]!=0 || words[6]>14)
            throw new Exception("Unexpected native reply for command "+cmd);
        ulong id=words[2] | ((ulong)words[3]<<32);
        if(!connection.HasValue){
            if(cmd!=7 || words[5]!=14 || words[6]!=0) throw new Exception("No idle RT54 preflight");
            connection=id;
        } else if(id!=connection.Value) throw new Exception("Connection changed during trial");
        return words;
    }
    static void Check(uint[] words, uint result, uint n) {
        if(words[5]!=result || words[6]!=n) throw new Exception("Unexpected transfer result "+words[5]+", count "+words[6]);
        for(int i=0;i<n;i++)if(words[11+6*i]!=0 || words[12+6*i]!=2)
            throw new Exception("Incomplete transfer "+i);
    }
    public void Preflight(){
        Check(Command(7),14,0); // Validates the new report ABI without opening the bus.
        uint[] before=Command(1);
        Check(before,0,8);
        if(before[10]!=1 || before[34]!=0 || before[40]!=4 || before[46]!=35)
            throw new Exception("Unexpected Windows baseline");
    }
    static void RequireRestore(uint[] after) {
        Check(after,11,4);
        if(after[16]!=0 || after[28]!=1) throw new Exception("Restore readback mismatch");
    }
    public string Observe(LinkEvents listener,long stopAt) {
        var plan=new R1Negotiation();
        string finish=Path.Combine(dir,"finish");
        long started=0,detached=0,nextRead=0,heldUntil=0;
        bool restore=false,hpd=false,trained=false;
        int cmd=0;
        string result="NO_MATCH";
        try{
            while(Now()<stopAt && !File.Exists(finish)){
                if(listener.Finished || listener.Errors!=0) throw new Exception("Live ETW stopped");
                LinkEvents.Item m;
                while((m=listener.Next())!=null){
                    if(m.Kind!="aux-error") events.WriteLine("{0},{1},{2},{3},{4}",m.Time,m.Received,m.Kind,m.Value,m.Extra);
                    if(!restore){
                        int ready=plan.Feed(m);
                        if(ready==0) continue;
                        long fresh=Now()-m.Time;
                        if(fresh<0 || fresh>33000000L) return "LATE_ACK_SKIPPED";
                        if(stopAt-Now()<160000000L) return "WINDOW_END";
                        cmd=ready;
                        started=Now();
                        heldUntil=started+140000000L;
                        // The driver snapshots and verifies its own rollback bytes.
                        uint[] r=Command(cmd);
                        restore=r[5]==9 || r[5]==7;
                        Check(r,9,10);
                        nextRead=Now();
                        result="APPLIED";
                    } else if(plan.SamePort(m)){
                        if(m.Kind=="exit") {result="EXIT_MODE";heldUntil=0;break;}
                        if(m.Kind=="cc"){
                            int side=R1Negotiation.Detect(m.Value);
                            if(side!=0 && side!=plan.Side) {result="NEW_DIRECTION";heldUntil=0;break;}
                            // A short Open/Open also occurs during a power-role swap.
                            if(side==0){if(detached==0)detached=Now();}else detached=0;
                        }
                        if(m.Kind=="hpd"){
                            if(m.Value==1) hpd=true;
                            else if(hpd){result="HPD_LOW";heldUntil=0;break;}
                        }
                    }
                }
                if(restore) {
                    long now=Now();
                    if(now>=heldUntil)break;
                    if(detached!=0 && now-detached>12000000L){result="CC_OPEN";break;}
                    if(now>=nextRead) {
                        uint[] r=Command(7);
                        Check(r,10,3);
                        uint ctrl=(cmd%2==0?12u:8u)+(cmd<=4?2u:3u);
                        if(r[10]!=ctrl || r[16]!=(cmd%2==0?32u:16u)) throw new Exception("Route lost");
                        if(!trained && ((r[22]&31)!=0 || File.Exists(Path.Combine(dir,"external-edid.bin")))){
                            // A lane count is an observed AUX write, not proof of successful training.
                            trained=true;
                            heldUntil=Math.Min(stopAt-10000000L,now+800000000L);
                        }
                        nextRead=now+((now-started<65000000L)?3000000L:30000000L);
                    }
                }
                Thread.Sleep(15);
            }
        } finally{
            if(restore) {
                RequireRestore(Command(8));
                uint[] end=Command(1);
                Check(end,0,8);
                if(end[10]!=1 || end[34]!=0)throw new Exception("Post-restore comparison failed");
            }
        }
        return result;
    }
    public void Dispose(){
        if(handle!=null)handle.Dispose();
        if(operations!=null)operations.Dispose();
        if(events!=null)events.Dispose();
    }
}
