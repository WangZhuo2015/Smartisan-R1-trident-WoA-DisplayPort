"""Turn anonymous, ordered protocol actions into synthetic TCPCI transactions.

Only the ordering, controller generation and fields used by the model are
preserved. The PD headers, mode payload, SOP, TX retry bits, standard-output
byte, successful transfers and host edges are reconstructed for testing.
"""
from pathlib import Path
import json
import struct
import subprocess
import sys

CONTROL = {'Accept': 3, 'PsRdy': 6, 'DrSwap': 9, 'PrSwap': 10, 'SoftReset': 13}
VDM = {'DiscoverModes': 3, 'ModesAck': 0x43, 'Enter': 4, 'EnterAck': 0x44,
       'Status': 0x10, 'StatusAck': 0x50, 'Configure': 0x11,
       'ConfigureAck': 0x51, 'Attention': 6}


def check(value, label):
    if not value:
        raise ValueError(label)


def packet(direction, verb, value=0):
    role = 0x60 if direction == 'tx' else 0x40
    if verb in CONTROL:
        return bytes((role | CONTROL[verb], 0)).hex()
    payload = b''
    if verb in ('StatusAck', 'Attention'):
        payload = struct.pack('<I', value << 7)
    elif verb == 'Configure':
        payload = bytes((6, value, 0, 0))
    elif verb in ('ModesAck', 'Status'):
        payload = bytes(4)
    position = 0 if verb in ('DiscoverModes', 'ModesAck') else 1
    header = bytes((role | 15, 0x20 if payload else 0x10,
                    VDM[verb], 0x80 | position, 1, 0xff))
    return (header + payload).hex()


def expand(records):
    for record in records:
        if record[0] == 'repeat':
            _, count, pair = record
            for _ in range(count):
                yield from pair
        else:
            yield record


def load_cases():
    src = Path(__file__).with_name('cases.json')
    result = {}
    for key, case in json.loads(src.read_text(encoding='utf-8')).items():
        rows = []
        for ordinal, (port, kind, *args) in enumerate(expand(case['events']), 1):
            if kind in ('tx', 'rx'):
                args = [packet(kind, *args)]
            rows.append([ordinal, port, kind, *args])
        result[key] = (rows, case['expected'])
    return result


END=0xffffffff
def inp(k,i,arg=0,b=b''):
    check(len(b)<=32,'message size')
    return struct.pack('<4I32s',k,i,arg,len(b),b)
def command(i,reg,val):
    return inp(2,i,reg,bytes([val]))
def pd(t,i,b):
    if t=='rx':return inp(3,i,0,bytes((len(b)+1,0))+b)
    return inp(2,i,0x51,bytes((len(b),))+b)+command(i,0x50,0x30)
def feed(rows,host=True,redact=False):
    side={}
    have=None
    for i,pc,t,*v in rows:
        if t=='cc':yield inp(1,i,v[0])
        if t=='read':yield inp(8,i,0x1d,bytes(v))
        if t=='ctl':
            side[pc]=v[0]&1
            yield command(i,0x19,v[0])
        if t=='mux' and pc in side:
            # PE 137 gives the selected MUXControl. PM 168 gives orientation.
            yield command(i,0x18,0x62|side[pc]|(v[0]<<2))
        if t in ('tx','rx'):
            b=bytes.fromhex(v[0])
            if redact and len(b)>=6 and (b[2]&31)==3:continue
            yield pd(t,i,b)
        if t=='hard':yield inp(7,i)
        if t=='stop':
            side.clear()
            yield inp(6,i)
        if t=='host' and host:
            if have is not None and have!=v[0]:yield inp(5,i,0)
            have=v[0]
            yield inp(5,i,1)
        if t in ('dx','d0') and host and have is None:
            # A live controller before the trace began. D0 exit alone is
            # NOT a PnP removal. Use the next *new* UCX generation for turnover.
            yield inp(5,i,1)
            have=v[0]
    yield inp(99,END)
def simulate(binary,events):
    proc=subprocess.run([str(binary)],input=b''.join(events),capture_output=True,check=True)
    return [list(map(int,r.split()))for r in proc.stdout.splitlines()]
