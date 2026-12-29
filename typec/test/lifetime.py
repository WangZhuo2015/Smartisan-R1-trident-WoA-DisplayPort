"""Probe missing, late, reordered and duplicate notifications independently
of display identity. Only the positive and negative references name cases.
"""
from timeline import check, feed, inp, load_cases, simulate, struct, sys, Path

def series(raw,exe):
    def get(n):return raw[f'case-{n:02}'][0]
    def cmds(seq):return [row[1] for row in simulate(exe,seq)]
    trials={}
    def expect(name,seq,want):
        observed=cmds(seq)
        check(observed==want,(name,want,observed))
        trials[name]=observed
    for a,b in [(23,24),(25,26)]:
        rows=get(a)+get(b)
        title=f'case-{a}-case-{b}:'
        ack=next(i for i,_,t,*v in get(b) if t=='rx' and v[0][4:6]=='51')
        pair=list(feed(rows,host=False))
        expect(title+'host-generation',feed(rows),[3,8])
        expect(title+'host-events-missing',pair,[3,8])
        expect(title+'previous-host-still-enabled',list(feed(get(a)))[:-1]+list(feed(get(b),host=False)),[3,8])
        expect(title+'no-port-stop',feed([r for r in rows if r[2]!='stop']),[3,8])
        # With no preceding state and all Host observations suppressed, the
        # initial attach and an overlap cannot be told apart. Negative control.
        expect(title+'isolated-no-host-history',feed(get(b),host=False),[4,8])
        cold=list(feed(get(b),host=False))
        expect(title+'existing-host-at-registration',[inp(5,0,1)]+cold,[ ])
        # The same offer arriving twice is documented WDM behavior.
        expect(title+'duplicate-existing-host',[inp(5,0,1)]*2+cold,[])
        expect(title+'old-host-departed',[inp(5,0,1),inp(5,0,0)]+cold,[])
        p=next(j for j,x in enumerate(cold) if struct.unpack_from('<II',x)==(3,ack))
        expect(title+'remove-after-ack',[inp(5,0,1)]+cold[:p+1]+[inp(5,ack,0)]+cold[p+1:],[])
    for n in (1,2):
        r=get(n)
        attach=list(feed(r))
        ok=[4,8]
        name=f'case-{n:02}:'
        expect(name+'initial-attach',attach,ok)
        for kind in (13,14):
            expect(name+'RT54-unavailable-'+str(kind),[inp(kind,0)]+attach,[])
        for kind in (11,15,16):
            close=inp(kind,1000000)
            got=simulate(exe,attach[:-1]+[close]+attach[-1:])
            check([r[1] for r in got]==ok and got[-1][0]==1000000,(name,kind,got))
            trials[name+'close-'+str(kind)]=ok
        expect(name+'suspend-resume-stale-snapshot',attach[:-1]+[inp(11,0),inp(12,0),
                  inp(8,0,0x1d,b'\x09')]+[e for e in attach if struct.unpack_from('<I',e)[0]!=1],ok)
        expect(name+'duplicate-host-after-ack',attach[:-1]+[inp(5,0,1)]*2+attach[-1:],ok)
        expect(name+'no-arrival-after-detach',[inp(5,0,1),inp(5,0,0)]+attach,[])
        # Physical unplug, fresh host arrives either before or after ACK.
        ack=next(i for i,_,t,*v in r if t=='rx' and v[0][4:6]=='51')
        ix=next(i for i,e in enumerate(attach) if struct.unpack_from('<II',e)==(3,ack))
        for offset in (0,1):
            expected=[4,8,4,8]
            events=attach[:-1]+attach[:ix+offset]+[inp(5,0,1)]+attach[ix+offset:]
            expect(name+'new-generation-'+str(offset),events,expected)
    return trials

if __name__=='__main__':
    t=series(load_cases(),Path(sys.argv[1]).resolve())
    print('PASS',len(t),'port lifecycle and missing-event controls')
