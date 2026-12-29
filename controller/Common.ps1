$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
. "$PSScriptRoot\Target.ps1"
$target='ACPI\QCOM0220\F'
$gpi='ACPI\QCOM02F4\1'
$spi='ACPI\QCOM021E\9'
$expect=$targetPolicy.dsdt
$os=Get-CimInstance Win32_OperatingSystem
if((Get-CimInstance Win32_Processor | Select-Object -First 1).Architecture -ne 12){throw 'Wrong CPU'}
if(-not ('Ic15Native' -as [type])){
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;
public static class Ic15Native {
 [DllImport("kernel32.dll",SetLastError=true)] static extern uint GetSystemFirmwareTable(uint p, uint t, [Out] byte[] b, uint n);
 [DllImport("cfgmgr32.dll", CharSet=CharSet.Unicode, ExactSpelling=true)] static extern uint CM_Locate_DevNodeW(out uint d,string s,uint flags);
 [DllImport("cfgmgr32.dll", ExactSpelling=true)] static extern uint CM_Open_DevNode_Key(uint d,uint acc,uint profile,uint disp,out IntPtr key,uint flags);
 [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint state);
 public static byte[] Dsdt(){
  const uint p=0x41435049, t=0x54445344;
  uint n=GetSystemFirmwareTable(p,t,null,0);
  if(n==0 || n>2000000) throw new Exception("DSDT size "+n);
  byte[] b=new byte[n];
  if(GetSystemFirmwareTable(p,t,b,n)!=n) throw new Exception("DSDT read");
  return b;
 }
 public static RegistryKey Params(bool write){
  uint d; IntPtr p;
  uint cr=CM_Locate_DevNodeW(out d,@"ACPI\QCOM0220\F",0);
  if(cr!=0) throw new Exception("CM_Locate "+cr);
  cr=CM_Open_DevNode_Key(d,0x20019,0,1,out p,0);
  if(cr!=0) throw new Exception("CM_Open "+cr);
  using(RegistryKey hw=RegistryKey.FromHandle(new SafeRegistryHandle(p,true))){
   RegistryKey k=hw.OpenSubKey(@"Instance\15",write);
   if(k==null) throw new Exception("Hardware key lacks Instance 15");
   return k;
  }
 }
}
'@
}
$dsdt=[Ic15Native]::Dsdt()
$dsdtHash=[BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($dsdt)).Replace('-','')
if($dsdtHash -ne $expect -or $dsdt.Length -ne 247943){throw "DSDT mismatch $dsdtHash $($dsdt.Length)"}
function Read-Config {
 $k=[Ic15Native]::Params($false)
 try{
  [pscustomobject]@{GPII=$k.GetValue('GPII');Kind=$k.GetValueKind('GPII').ToString();OpMode=$k.GetValue('OpMode');QUPType=$k.GetValue('QUPType')}
 }finally{$k.Dispose()}
}
function Save-Json($object,[string]$path){
 $object|ConvertTo-Json -Depth 8|Set-Content -LiteralPath $path -Encoding UTF8
}
function Get-Ic15State {
 $devs=@(Get-PnpDevice -PresentOnly | Where-Object {$_.InstanceId -match '^ACPI\\QCOM(02F4|021E|0220|0304)\\' -or $_.Class -eq 'Display'})
 $rows=foreach($dev in $devs){
  $id=$dev.InstanceId
  $prop=Get-PnpDeviceProperty -InstanceId $id -KeyName DEVPKEY_Device_ProblemStatus,DEVPKEY_Device_DevNodeStatus
  $st=($prop | Where-Object KeyName -eq 'DEVPKEY_Device_ProblemStatus').Data
  $dn=($prop | Where-Object KeyName -eq 'DEVPKEY_Device_DevNodeStatus').Data
  $irq=@(Get-CimAssociatedInstance -InputObject $dev -ResultClassName Win32_IRQResource -ErrorAction SilentlyContinue | Select-Object -ExpandProperty IRQNumber | Sort-Object -Unique)
  [pscustomobject]@{Id=$id;Service=$dev.Service;Status=$dev.Status;Problem=[int]$dev.ConfigManagerErrorCode;ProblemStatus=if($null -ne $st){'0x{0:X8}' -f $st}else{$null};Started=[bool]($dn -band 8);IRQ=$irq}
 }
 $drivers=foreach($dr in (Get-CimInstance Win32_SystemDriver | Where-Object Name -in 'qci2c','qcGPI','qcspi')){
  [pscustomobject]@{Name=$dr.Name;State=$dr.State;SHA256=(Get-FileHash -LiteralPath $dr.PathName).Hash}
 }
 $spiKey=Get-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Enum\$spi\Device Parameters\Instance\9"
 [pscustomobject]@{
  Utc=[DateTime]::UtcNow.ToString('o');Tick=[Environment]::TickCount;Boot=$os.LastBootUpTime.ToUniversalTime().ToString('o')
  Os=$os.Version;Dsdt=$dsdtHash;Bytes=$dsdt.Length
  Params=Read-Config;Spi9=@{GPII=$spiKey.GPII;Block=$spiKey.QUPBlock;OpMode=$spiKey.OpMode}
  Devices=@($rows);Drivers=@($drivers)
 }
}
function Test-Neighbors($s) {
 $q=$s.Devices|Where-Object Id -eq $gpi
 $p=$s.Devices|Where-Object Id -eq $spi
 return ($null -ne $q -and $q.Started -and $q.Problem -eq 0 -and ($q.IRQ -join ',') -eq '312,314' -and $null -ne $p -and $p.Started -and $p.Problem -eq 0 -and $s.Spi9.GPII -eq 3 -and $s.Spi9.Block -eq 1)
}
function Assert-OriginalStack($s,[int]$value) {
 $dev=$s.Devices|Where-Object Id -eq $target
 if ($dev.Service -ne 'qci2c' -or ($dev.IRQ -join ',') -ne '391') {throw 'IC15 identity or IRQ changed'}
 if ($s.Params.Kind -ne 'DWord' -or $s.Params.GPII -ne $value -or $s.Params.OpMode -ne 1 -or $s.Params.QUPType -ne 1) {throw 'IC15 params mismatch'}
 if (!(Test-Neighbors $s)) {throw 'QGP1 or SPI9 mismatch'}
 if (($s.Drivers|Where-Object Name -eq 'qci2c').SHA256 -ne $targetPolicy.qci2c -or ($s.Drivers|Where-Object Name -eq 'qcGPI').SHA256 -ne $targetPolicy.qcGPI) {throw 'Drivers differ from decoded build'}
}
