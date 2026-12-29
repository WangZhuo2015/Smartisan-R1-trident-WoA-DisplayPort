using System;
using System.Runtime.InteropServices;
using System.ComponentModel;
using System.Security.Cryptography;
using Microsoft.Win32.SafeHandles;

public static class Rt54 {
    [DllImport("kernel32.dll",SetLastError=true)]
    static extern uint GetSystemFirmwareTable(uint provider, uint table, [Out] byte[] buffer, uint count);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_Device_Interface_List_SizeW(out uint count, ref Guid guid, string id, uint flags);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_Device_Interface_ListW(ref Guid guid, string id, IntPtr data, uint count, uint flags);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,ExactSpelling=true,SetLastError=true)]
    static extern SafeFileHandle CreateFileW(string path, uint access, uint share, IntPtr security, uint type, uint flags, IntPtr template);
    [DllImport("kernel32.dll",SetLastError=true,ExactSpelling=true)]
    static extern bool DeviceIoControl(SafeFileHandle h, uint code, IntPtr input, int inputSize,
        [Out] byte[] output, int outputSize, out uint bytes, IntPtr overlapped);
    [DllImport("kernel32.dll")]
    public static extern uint SetThreadExecutionState(uint flags);

    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Locate_DevNodeW(out uint node,string name,uint flags);
    [DllImport("cfgmgr32.dll",CharSet=CharSet.Unicode,ExactSpelling=true)]
    static extern uint CM_Get_DevNode_Registry_PropertyW(uint node,uint property, out uint type,[Out] byte[] buf,ref uint size,uint flags);
    static int RecentState(uint node) {
        uint size=56,kind;
        byte[] p=new byte[size];
        uint cr=CM_Get_DevNode_Registry_PropertyW(node,0x1f,out kind,p,ref size,0);
        if(cr!=0 || size<8 || kind!=3) return -1;
        return BitConverter.ToInt32(p,4);
    }
    public static string[] PowerSamples;
    public static uint[] ReadWithPower(string instance) {
        uint controller,gpi,device;
        if(CM_Locate_DevNodeW(out controller,@"ACPI\QCOM0220\F",0)!=0 ||
           CM_Locate_DevNodeW(out gpi,@"ACPI\QCOM02F4\1",0)!=0 ||
           CM_Locate_DevNodeW(out device,instance,0)!=0) throw new Exception("Missing ACPI node");
        var samples=new System.Collections.Generic.List<string>();
        samples.Add("utc,ic15,qgp1,rt54");
        using(var stop=new System.Threading.ManualResetEvent(false)) {
            var thread=new System.Threading.Thread(delegate(){
                do {
                    samples.Add(String.Format("{0:o},{1},{2},{3}",DateTime.UtcNow,RecentState(controller),RecentState(gpi),RecentState(device)));
                } while(!stop.WaitOne(35));
            });
            thread.IsBackground=true;
            thread.Start();
            try {
                System.Threading.Thread.Sleep(200);
                return Execute(instance,false);
            } finally {
                System.Threading.Thread.Sleep(1100);
                stop.Set();
                thread.Join();
                PowerSamples=samples.ToArray();
            }
        }
    }
    public static byte[] Ssdt() {
        const uint p=0x41435049, t=0x54445353;
        uint n=GetSystemFirmwareTable(p,t,null,0);
        if(n==0) return new byte[0];
        if(n>2000000) throw new Exception("SSDT size "+n);
        byte[] data=new byte[n];
        if(GetSystemFirmwareTable(p,t,data,n)!=n) throw new Win32Exception(Marshal.GetLastWin32Error());
        return data;
    }
    public static byte[] Dsdt() {
        const uint p=0x41435049, t=0x54445344;
        uint n=GetSystemFirmwareTable(p,t,null,0);
        if(n==0 || n>2000000) throw new Exception("DSDT size "+n);
        byte[] data=new byte[n];
        if(GetSystemFirmwareTable(p,t,data,n)!=n) throw new Win32Exception(Marshal.GetLastWin32Error());
        return data;
    }
    public static string Path(string instance) {
        Guid id=new Guid("77c51374-a460-4172-ab33-aa715a829544");
        uint len;
        uint cr=CM_Get_Device_Interface_List_SizeW(out len,ref id,instance,0);
        if(cr!=0 || len<3 || len>65536) throw new Exception("Interface size status "+cr+" length "+len);
        IntPtr buf=Marshal.AllocHGlobal(checked((int)len*2));
        try {
            cr=CM_Get_Device_Interface_ListW(ref id,instance,buf,len,0);
            if(cr!=0) throw new Exception("Interface list status "+cr);
            string[] paths=Marshal.PtrToStringUni(buf,(int)len).Split(new char[]{'\0'},StringSplitOptions.RemoveEmptyEntries);
            string prefix=@"\\?\"+instance.Replace('\\','#')+"#";
            if(paths.Length!=1 || !paths[0].StartsWith(prefix,StringComparison.OrdinalIgnoreCase)) throw new Exception("Expected one RT54 device interface");
            return paths[0];
        } finally {
            Marshal.FreeHGlobal(buf);
        }
    }
    public static uint[] Execute(string instance,bool test) {
        string path=Path(instance);
        using(SafeFileHandle h=CreateFileW(path,0xc0000000,0,IntPtr.Zero,3,0,IntPtr.Zero)) {
            if(h.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
            byte[] buf=new byte[364];
            uint n;
            if(!DeviceIoControl(h,test ? 0x22e008u : 0x22e004u,IntPtr.Zero,0,buf,buf.Length,out n,IntPtr.Zero))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            uint[] result=new uint[91];
            Buffer.BlockCopy(buf,0,result,0,buf.Length);
            if(n!=buf.Length || result[0]!=2 || result[1]!=(test?1:0) || result[6]>14)
                throw new Exception("Malformed RT54 result");
            return result;
        }
    }
}
