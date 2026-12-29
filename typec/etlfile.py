"""Offline ETL adapter. 64-bit Windows EventRecord ABI from SDK 26100.
The archived WPP mappings are the ones validated for R1 build 22000 (L).
UcmTcpciCx and UCX are optional. No provider or session is started here.
"""
import ctypes as C,json,sys,uuid
from pathlib import Path
class GUID(C.Structure):_fields_=[('b',C.c_ubyte*16)]
class Desc(C.Structure):
 _fields_=[('Id',C.c_uint16),('Version',C.c_uint8),('Channel',C.c_uint8),('Level',C.c_uint8),('Opcode',C.c_uint8),('Task',C.c_uint16),('Keyword',C.c_uint64)]
class Header(C.Structure):
 _fields_=[('Size',C.c_uint16),('HeaderType',C.c_uint16),('Flags',C.c_uint16),('EventProperty',C.c_uint16),('ThreadId',C.c_uint32),('ProcessId',C.c_uint32),('TimeStamp',C.c_int64),('ProviderId',GUID),('EventDescriptor',Desc),('ProcessorTime',C.c_uint64),('ActivityId',GUID)]
class Record(C.Structure):
 _fields_=[('EventHeader',Header),('BufferContext',C.c_uint32),('ExtendedDataCount',C.c_uint16),('UserDataLength',C.c_uint16),('ExtendedData',C.c_void_p),('UserData',C.c_void_p),('UserContext',C.c_void_p)]
class LogFile(C.Structure):
 _fields_=[('LogFileName',C.c_wchar_p),('LoggerName',C.c_wchar_p),('CurrentTime',C.c_int64),('BuffersRead',C.c_uint32),('ProcessTraceMode',C.c_uint32),('CurrentEvent',C.c_ubyte*88),('LogfileHeader',C.c_ubyte*280),('BufferCallback',C.c_void_p),('BufferSize',C.c_uint32),('Filled',C.c_uint32),('EventsLost',C.c_uint32),('EventRecordCallback',C.c_void_p),('IsKernelTrace',C.c_uint32),('Context',C.c_void_p)]
import struct
KEYS={uuid.UUID(g).bytes_le:(k,ids) for g,k,ids in [
 ('ad4cadc7-7fb8-3575-8e7e-67861a658655','pm',(27,88,168,221)),
 ('b5105a09-aecb-3660-05c0-dc40cc2fcd7f','pe',(137,248,462)),
 ('9ce1d0b7-d928-3cb2-f221-8fda5cc475a8','tx',(71,72)),
 ('cfc2d0ea-fef3-30ad-7284-c1f16db82dbe','rx',(26,27)),
 ('f7702a67-572a-3b17-361b-434cb49ccfd5','port',(15,22,25)),
 ('36da592d-e43a-4e28-af6f-4bc57c5a11e8','ucx',(64,68)),
 ('c514638f-7723-485b-bcfc-96565d735d4a','acpi',(7,))]}

PROVIDER=uuid.UUID('23fbfcf1-0b8a-4035-ba59-7bb4634c0172').bytes_le
ROW=struct.Struct('<QQQ6I')
def check(value,why):
    if not value:raise ValueError(why)
def read_etl(path):
    path=Path(path)
    check(path.is_file() and path.suffix.lower()=='.etl','need a saved ETL')
    check(C.sizeof(Record)==112 and C.sizeof(LogFile)==448 and LogFile.EventRecordCallback.offset==424,'64-bit Windows')
    adv=C.WinDLL('advapi32',use_last_error=True)
    adv.OpenTraceW.argtypes=[C.POINTER(LogFile)];adv.OpenTraceW.restype=C.c_uint64
    adv.ProcessTrace.argtypes=[C.POINTER(C.c_uint64),C.c_uint32,C.c_void_p,C.c_void_p];adv.ProcessTrace.restype=C.c_uint32
    adv.CloseTrace.argtypes=[C.c_uint64];adv.CloseTrace.restype=C.c_uint32
    watch=[];other=[];errors=[];records=0
    @C.WINFUNCTYPE(None,C.POINTER(Record))
    def on_event(ptr):
        nonlocal records
        records+=1
        try:
            e=ptr.contents;h=e.EventHeader;d=h.EventDescriptor
            guid=bytes(h.ProviderId.b)
            if guid==PROVIDER:
                check((d.Id,d.Version,e.UserDataLength)==(1,1,ROW.size) and e.UserData and not h.Flags&8,'unknown R1Watch event')
                watch.append(ROW.unpack(C.string_at(e.UserData,ROW.size)))
                return
            k=KEYS.get(guid)
            if not k or d.Id not in k[1] or not e.UserData:return
            if bool(h.Flags&8)!=(k[0] not in ('ucx','acpi')):return
            other.append((h.TimeStamp,records-1,k[0],d.Id,C.string_at(e.UserData,e.UserDataLength)))
        except Exception as ex:
            if not errors:errors.append(str(ex))
    lf=LogFile();lf.LogFileName=str(path.resolve())
    # EVENT_RECORD, with system-time conversion. The observer embeds UTC
    # from original delivery even when ETW replays it at a later time.
    lf.ProcessTraceMode=0x10000000
    lf.EventRecordCallback=C.cast(on_event,C.c_void_p).value
    handle=adv.OpenTraceW(C.byref(lf))
    if handle==0xffffffffffffffff:raise C.WinError(C.get_last_error())
    try:rc=adv.ProcessTrace(C.byref(C.c_uint64(handle)),1,None,None)
    finally:adv.CloseTrace(handle)
    check(rc==0 and not errors,(rc,errors))
    # The file header and the EVENT_TRACE_LOGFILE counters are distinct.
    # Compile-time layout checks are in test/private_etw.c for this SDK.
    lost=struct.unpack_from('<I',lf.LogfileHeader,48)[0]
    buffers=struct.unpack_from('<I',lf.LogfileHeader,276)[0]
    clock=struct.unpack_from('<I',lf.LogfileHeader,272)[0]
    return watch,list(normalize(sorted(other))),dict(records=records,lost=max(lost,lf.EventsLost),buffersLost=buffers,sourceClock=clock)
def normalize(rows):
    """No product, serial, EDID, raw pointer, trace-state hash or port path is emitted."""
    ports={};hosts={};eps={}
    def num(m,x):return m.setdefault(x,len(m)+1)
    for time,idx,g,i,b in rows:
        if len(b)<8:continue
        pc=num(ports,b[:8]) if g not in ('acpi','ucx') else 0
        def row(name,*data):return [time,idx,pc,name,*data]
        if g=='port' and len(b)==8:
            yield row({15:'new',22:'start',25:'stop'}[i])
        elif g=='pm':
            if i in (27,88) and len(b)>=19:yield row('cc' if i==27 else 'read',b[8])
            if i==168 and len(b)==24:
                val,flip=struct.unpack_from('<II',b,8)
                check(val&1==flip,'orientation')
                yield row('ctl',val)
            if i==221 and len(b)==24 and struct.unpack_from('<I',b,20)[0]==121:yield row('detach')
        elif g=='pe':
            if i==137 and len(b)==16:yield row('mux',*struct.unpack_from('<II',b,8))
            if i==248 and len(b)==16:yield row('hpd',b[8])
            if i==462 and len(b)==24:
                before,after=struct.unpack_from('<I',b,12)[0],struct.unpack_from('<I',b,20)[0]
                if after==83:yield row('hard')
                if before and after==247:yield row('policyStop')
        elif g in ('tx','rx') and len(b) in (32,64):
            typ,dr,rev,pr,cp,mid=struct.unpack_from('<6I',b,8)
            count=struct.unpack_from('<I',b,32)[0] if len(b)==64 else 0
            check(0<=count<=7,'PDO count')
            header=typ|(dr<<5)|(rev<<6)|(pr<<8)|(mid<<9)|(count<<12)
            obj=b[36:36+4*count]
            # Preserve only DP structured VDMs and PD controls. Other exchanges,
            # including identity discovery, are opaque to the routing decision.
            if count and (typ!=15 or obj[2:4]!=b'\x01\xff'):continue
            if typ>31 or max(dr,pr)>1 or rev>3 or mid>7:continue
            yield row(g,(struct.pack('<H',header)+obj).hex())
        elif g=='ucx' and len(b)==20:
            code=struct.unpack_from('<I',b,16)[0]
            if i==68 and code in (0xebe00030,0xebe40060,0xebe40070):
                yield row({0xebe00030:'host',0xebe40060:'d0',0xebe40070:'dx'}[code],num(hosts,b[:16]))
            if i==64 and code in (0xebe00030,0xebe30050,0xebe30070):
                yield row({0xebe00030:'epNew',0xebe30050:'epDelete',0xebe30070:'epDrop'}[code],num(eps,b[:16]))
        elif g=='acpi' and len(b)==40 and b[2:30]==r'\_SB.UCP0.CCOT'.encode('utf-16le') and b[30]==0:
            yield row('ccot')
