"""Report PTCC query timing and optional R1 PD/HPD observations from saved ETL.
Purely descriptive. Cannot start a session, write a device or grant a route.
"""
from collections import Counter,defaultdict
from pathlib import Path
import sys,json
from etlfile import ROW,read_etl,check
NAMES=['','add','D0-in','inventory','host','query','result','skip','D0-out','end']
def examine(events):
    groups=defaultdict(dict)
    for event in events:
        e=tuple(event)
        check(len(e)==9 and all(isinstance(v,int) for v in e),'record shape')
        key,utc,ticks,seq,kind,value,detail,flags,ref=e
        check(key and seq and 0<kind<len(NAMES),'invalid instance, sequence or kind')
        check(groups[key].setdefault(seq,e)==e,'contradictory duplicates')
    instances=[]
    for instance,items in sorted(groups.items()):
        previous=prevTicks=0
        power=ready=False
        gaps=[];pairs=[];log=[];pending={};unmatched=[]
        epoch=0;host='unknown';intact=True
        for seq,(_,utc,ticks,_,kind,value,detail,flags,ref) in sorted(items.items()):
            if seq!=previous+1:
                gaps.append([previous+1,seq-1])
                power=ready=intact=False
                host='unknown'
            check(ticks>=prevTicks,'monotonic timestamp regression')
            previous=seq;prevTicks=ticks
            log.append(dict(seq=seq,kind=NAMES[kind],utc100ns=utc,uptime100ns=ticks,
                            value=value,detail=detail,flags=flags,ref=ref))
            if kind==1:
                epoch+=1
                power=ready=False
                host='unknown'
                intact=not value and not gaps
            elif kind==2:
                power=True
                epoch+=1
            elif kind==3:
                ready=(value==0 and not flags&~4 and detail in (0,1))
                host=('present' if detail else 'absent') if ready else 'unknown'
            elif kind==4:
                host='present' if value else 'absent'
            elif kind==5:
                pair=dict(request=seq,utc100ns=utc,version=value,size=detail,
                          inputCompatible=(value,detail,flags)==(1,56,15),
                          inD0=power,inventoryReady=ready,host=host,complete=False,
                          compatibleAfterWatch=False)
                pairs.append(pair)
                pending[seq]=(pair,ticks,epoch)
            elif kind==6:
                if ref not in pending:
                    unmatched.append(seq)
                    continue
                pair,t0,generation=pending.pop(ref)
                returned=(value,detail,flags)==(0,0x10038,127)
                pair.update(result=seq,status=hex(value),returnedV1=returned,
                            complete=True,elapsedUs=(ticks-t0)/10,
                            compatibleAfterWatch=bool(returned and pair['inputCompatible'] and
                                pair['inD0'] and pair['inventoryReady'] and power and ready
                                and intact and generation==epoch))
            elif kind in (8,9):
                power=False
                epoch+=1
                if kind==9:ready=False
        instances.append(dict(instance=instance,gaps=gaps,unmatchedResults=unmatched,pairs=pairs,
                              incompleteRequests=sorted(pending),records=log))
    distinct=sum(len(g) for g in groups.values())
    return dict(distinct=distinct,copies=len(events)-distinct,instances=instances)
def parse_event(row):
    utc,idx,pc,kind,*v=row
    if kind in ('rx','tx'):
        b=bytes.fromhex(v[0])
        if len(b)<2:return
        if len(b)==2:
            op=b[0]&31
            if op not in (10,13):return
            kind+='-'+('PR_Swap' if op==10 else 'Soft_Reset')
        else:
            word=int.from_bytes(b[2:6],'little')
            if (b[0]&31)!=15 or word&0xffff8020!=0xff018000:return
            op=word&31
            if op not in (4,5,6,17):return
            kind+='-'+{4:'enter',5:'exit',6:'attention',17:'configure'}[op]
            rsp=(word>>6)&3
            if rsp:kind+='-'+('','ack','nak','busy')[rsp]
        v=[]
    elif kind=='host':kind='ucx-host'
    elif kind in ('epDelete','epNew','epDrop','read','ccot','detach'):return
    return dict(utc100ns=utc,kind=kind,port=pc,data=v)
def overview(side,watch):
    trace=[x for x in map(parse_event,side) if x]
    counts=dict(sorted(Counter(e['kind'] for e in trace).items()))
    for instance in watch['instances']:
        for row in instance['records']:
            trace.append(dict(utc100ns=row['utc100ns'],kind='watch-'+row['kind'],
                              instance=instance['instance'],seq=row['seq']))
    trace.sort(key=lambda e:e['utc100ns'])
    return dict(counts=counts,timeline=trace)
def summary(events,side,info):
    watch=examine(events)
    return dict(etl=info,watch=watch,**overview(side,watch),
        limits='Query shape and ordering only. UCX is not a Host notification. '
               'No R1Watch records means unknown. Clock alignment requires the same capture clock. '
               'No display, PMIC call or TUSB544 write can be confirmed by this tool.')
def main():
    if len(sys.argv)!=2:raise SystemExit('python -B Decode.py saved.etl')
    print(json.dumps(summary(*read_etl(Path(sys.argv[1]))),indent=2))
if __name__=='__main__':main()
