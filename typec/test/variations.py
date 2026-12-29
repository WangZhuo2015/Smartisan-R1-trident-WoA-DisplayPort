"""Metamorphic tests. Perturb only protocol facts. The production C binary
gets neither a case label nor a timestamp. Keep the actual event ordering.
"""
from timeline import check, feed, inp, simulate, struct
from collections import Counter

def isvdm(row,kind,op):
    return row[2]==kind and len(row[3])>=12 and bytes.fromhex(row[3])[2]==op

def transform(rows,flip=False,pin=None,fault='',device=0):
    for item in rows:
        r=item.copy()
        if flip and r[2] in ('cc','read'):
            v=r[3]
            r[3]=(v&0xf0)|((v&3)<<2)|((v>>2)&3)
        if flip and r[2]=='ctl':r[3]^=1
        if pin and r[2]=='mux':r[3]=3 if pin in (8,32) else 2
        if fault=='wrongSide' and r[2]=='ctl':r[3]^=1
        if fault=='missingMux' and r[2]=='mux':continue
        if fault=='missingEnter' and isvdm(r,'rx',0x44):continue
        if isvdm(r,'tx',0x11):
            if fault=='missingConfig':continue
            b=bytearray.fromhex(r[3])
            if pin:b[7]=pin
            if fault=='multiplePins':b[7]=12
            if fault=='USB':b[6]=0
            r[3]=b.hex()
        if isvdm(r,'rx',0x51):
            if fault=='lost':continue
            b=bytearray.fromhex(r[3])
            if fault=='nak':b[2]=0x91
            if fault=='busy':b[2]=0xd1
            if fault=='badPosition':b[3]^=3
            if fault=='otherSvid':b[5]=0x80
            if fault=='reset':yield r[:2]+['hard']
            if fault=='detach':yield r[:2]+['cc',0]
            r[3]=b.hex()
        if device and isvdm(r,'tx',0x03):
            # Synthetic unrelated SOP discovery. No hardware IDs from captures.
            seed=struct.pack('<I',device)
            yield r[:2]+['tx','6f10018000ff']
            yield r[:2]+['rx','4f20418000ff'+seed.hex()]
        if device and isvdm(r,'rx',0x43):
            b=bytearray.fromhex(r[3])
            # No route decision should depend on raw Discover Modes arguments
            # once Windows has already chosen and confirmed a compatible pin.
            for pos in range(6,len(b)):b[pos]^=device&255
            r[3]=b.hex()
        yield r

def check_traces(raw,exe,expected):
    counters=Counter()
    for tag,want in expected.items():
        rows=raw[tag][0]
        if not any(isvdm(r,'tx',0x11) for r in rows):continue
        def prove(events,answer,case):
            got=simulate(exe,events)
            check(got==answer,(tag,case,got,answer))
            counters[case]+=1
        for flip in (False,True):
            for pin in (4,8,16,32):
                answer=[]
                for i,cmd,ctl,aux,count in want:
                    if cmd==8:answer.append([i,cmd,ctl,aux,count]);continue
                    side2=(cmd%2==0) ^ flip
                    mixed=pin in (8,32)
                    answer.append([i,(5 if mixed else 3)+side2,
                                  (11 if mixed else 10)+4*side2,32 if side2 else 16,count])
                prove(feed(transform(rows,flip,pin)),answer,'laneOrientation')
        for device in (0x2a0110,0xabcdeef):
            prove(feed(transform(rows,device=device)),want,'discoveryChanged')
        for fault in ('wrongSide','missingMux','missingEnter','missingConfig','multiplePins','USB',
                      'lost','nak','busy','badPosition','otherSvid','reset','detach'):
            prove(feed(transform(rows,fault=fault)),[],fault)
        events=[block[j:j+48] for block in feed(rows) for j in range(0,len(block),48)]
        for label in ('transportError','SOPprime','txFailed'):
            cases=[]
            for blob in events:
                kind,i,arg,n,b=struct.unpack('<4I32s',blob)
                if label=='transportError' and kind==2 and arg==0x18:
                    blob=inp(9,i,arg,b[:n])
                if kind==3 and b[4]==0x51:
                    if label=='SOPprime':blob=inp(3,i,0,b[:1]+b'\1'+b[2:n])
                    if label=='txFailed':cases.append(inp(10,i))
                cases.append(blob)
            prove(cases,[],label)
    return dict(counters)
