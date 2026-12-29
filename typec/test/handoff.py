"""Exercise Host turnover at observed SOP boundaries. Host order here is
synthetic. Do not attribute these sequences or simulated output to live hardware.
"""
from timeline import check, feed, inp, load_cases, simulate, struct, sys, json, Path
from variations import isvdm,transform
from collections import Counter
def first_window(rows):
    ack=next((e for e in rows if isvdm(e,'rx',0x51)),None)
    if ack is None:return [],'missingConfigureAck'
    window=[]
    for r in rows:
        window.append(r)
        if r[0]<=ack[0]:continue
        if r[2] in ('stop','new','hard') or isvdm(r,'rx',0x51):
            return [],'replacedBeforeHpd'
        if r[2:]==['hpd',1] and r[1]==ack[1]:
            return window,None
    return [],'noHpdHigh'
def windows():
    for name,(events,_) in load_cases().items():
        rows,why=first_window(events)
        yield name,events,rows,why
def shifted(rows,edge,duplicate=False):
    # Replace only the UCX proxy, inject an initially present host and a
    # specific replacement pair. Insert at a boundary within the existing
    # event order. No wall clock or display identifier reaches the C code.
    stream=list(feed(rows,host=False))
    index=lambda e:struct.unpack_from('<I',e,4)[0]
    ack=next(e for e in rows if isvdm(e,'rx',0x51))
    attn=next(e for e in rows if e[0]>ack[0] and e[1]==ack[1] and isvdm(e,'rx',6) and
              len(e[3])==20 and bytes.fromhex(e[3])[6]&128)
    check(any(r[2:]==['hpd',1] and r[0]>attn[0] for r in rows),'missing HPD confirmation')
    i=ack[0] if 'ack' in edge else attn[0]
    mark=next(k for k,e in enumerate(stream) if index(e)==i)+int(edge.startswith('after'))
    initial=inp(5,0,1)
    insert=[inp(5,i,0),inp(5,i,1)]
    if duplicate:insert.append(inp(5,i,1))
    return [initial]+stream[:mark]+insert+stream[mark:]
def cmds(exe,events):
    return [r[1] for r in simulate(exe,events)]
def delayed(rows,when):
    # Host turnover immediately before receipt of HPD high, after ACK.
    # Move dispatch, not the CC/PD transaction stream.
    seq=shifted(rows,'before-hpd')
    pos=next(j for j,row in enumerate(seq) if j>0 and struct.unpack_from('<I',row)[0]==5)
    alert=seq[pos+2]
    typ,idx=struct.unpack_from('<II',alert)
    check(typ==3 and alert[20]==6 and alert[24]&128,'Attention with HPD')
    if when=='queued':
        return seq[:pos]+[inp(17,idx)]+seq[pos:pos+3]+[inp(18,idx)]+seq[pos+3:]
    op=19 if when=='opening' else 20
    return seq[:pos]+[struct.pack('<I',op)+alert[4:]]+seq[pos:pos+2]+seq[pos+3:]
def usb_only(events):
    def is_dp(e):
        if e[2] not in ('tx','rx'):return False
        b=bytes.fromhex(e[3])
        return len(b)>=6 and b[0]&31==15 and b[4:6]==b'\x01\xff'
    return [r for r in events if not is_dp(r)]
def exercise(exe):
    stats=Counter()
    records=[]
    skipped={}
    for name,events,rows,why in windows():
        reduced=usb_only(events)
        if reduced:
            check(not cmds(exe,feed(reduced)),('no DP context',name))
            stats['withoutDpVDMs']+=1
            # No transactions after D0 return except ordinary role traffic.
            idle=[inp(11,0),inp(12,0)]+list(feed(reduced))
            check(not cmds(exe,idle),('idle wake',name))
            stats['idleResume']+=1
        if why:
            skipped[name]=why
            continue
        observed=cmds(exe,feed(rows))
        forced=cmds(exe,feed(rows,host=False))
        check(len(forced)==2 and forced[-1]==8,name+' isolated control')
        check(not cmds(exe,[inp(5,0,1),*feed(rows,host=False)]),name+' existing Host')
        record=dict(case=name,throughFirstHpdProxy=observed,noHostContext=forced,oldHostStillHere=[])
        for edge in ('before-ack','after-ack','before-hpd','after-hpd'):
            values=cmds(exe,shifted(rows,edge))
            record[edge]=values
            for flip in (False,True):
                for pin in (4,8,16,32):
                    changed=list(transform(rows,flip=flip,pin=pin))
                    want=(7-forced[0] if flip else forced[0])+(2 if pin in (8,32) else 0)
                    answer=[] if edge=='after-hpd' else [want,8]
                    result=cmds(exe,shifted(changed,edge,True))
                    check(result==answer,(name,edge,flip,pin,result,answer))
                    stats[edge]+=1
                    if edge=='before-hpd':
                        for when in ('queued','opening','sent'):
                            expect=answer if when=='sent' else []
                            got=cmds(exe,delayed(changed,when))
                            check(got==expect,(name,when,flip,pin,got,expect))
                            stats[when]+=1
        records.append(record)
    check(len(records)==21 and len(skipped)==17,'historical HPD windows')
    for kind in ('before-ack','after-ack','before-hpd','after-hpd','queued','opening','sent'):
        check(stats[kind]==168, kind)
    check(stats['withoutDpVDMs']==stats['idleResume']==28,'USB-only controls')
    return dict(stress=dict(stats),cases=records,excludedFromHostShift=skipped,
        limits='Host removal, arrival and duplicates are injected. The HPD edge is the incoming DP Attention VDO, before its WPP HPD confirmation. No activation or RT54 readback on a phone.')
if __name__=='__main__':
    report=exercise(Path(sys.argv[1]).resolve())
    if len(sys.argv)>2:Path(sys.argv[2]).write_text(json.dumps(report,indent=2)+'\n')
    print('PASS Host ordering and USB-only controls',report['stress'])
