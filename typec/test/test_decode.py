"""Host tests only. Re-emit the actual C observer's records via a Windows private ETL."""
from common import *
import sys,subprocess,struct
sys.path.insert(0,str(TOP))
from Decode import examine,read_etl,ROW,summary
def run(host):
    raw=subprocess.check_output([host/'test_observer.exe','fixture'])
    rows=list(ROW.iter_unpack(raw))
    check(len(rows)==16,'fixture')
    ref=examine(rows)
    check(ref['distinct']==11 and ref['copies']==5,'late capture')
    test=ref['instances'][0]
    check(len(test['pairs'])==2 and all(p['compatibleAfterWatch'] for p in test['pairs']),'matching')
    check(test['pairs'][0]['host']=='absent' and test['pairs'][1]['host']=='absent','host inventory')
    check(ref==examine(rows[::-1]),'out-of-order delivery')
    unique=rows[:5]+rows[10:]
    def case(what,edit):
        sample=[list(e) for e in unique]
        edit(sample)
        trace=examine(sample)['instances'][0]
        check(not any(p['compatibleAfterWatch'] for p in trace['pairs']),what)
    case('missing lead-in',lambda t:t.pop(0))
    case('missing inventory',lambda t:t.pop(2))
    case('inventory failure',lambda t:t[2].__setitem__(5,0xc0000001))
    case('multiple hosts',lambda t:t[2].__setitem__(7,8))
    case('unknown power',lambda t:t[1].__setitem__(4,8))
    case('gap',lambda t:t.pop(1))
    check(not examine([])['instances'],'no inference from missing driver')
    for name in ('early','cross','multiple'):
        data=subprocess.check_output([host/'test_observer.exe','fixture-'+name])
        item,=examine(list(ROW.iter_unpack(data)))['instances']
        pair,=item['pairs']
        check(pair['complete'] and pair['returnedV1'] and not pair['compatibleAfterWatch'],name)
        check(pair['inventoryReady']==(name=='cross'),'inventory '+name)
    print('PASS before inventory, crossing a D0 exit and multiple hosts')
    for name,modified in (
        ('no response',unique[:4]),
        ('incomplete',unique[2:]),
        ('mismatch',[*unique[:4],(*unique[4][:7],1,4)]),
        ('pending at stop',unique[:4]+unique[-2:]),
        ('missing client',[*unique[:3],(*unique[3][:7],14,0),unique[4]]),
        ('negative result',[*unique[:4],(*unique[4][:5],0xc0000001,*unique[4][6:])]),
        ('zero result flags',[*unique[:4],(*unique[4][:7],0,4)])):
        check(not any(p['compatibleAfterWatch'] for p in examine(modified)['instances'][0]['pairs']),name)
    try:examine([*unique,(*unique[3][:7],3,0)])
    except ValueError:pass
    else:raise AssertionError('sequence collision')
    if sys.platform!='win32':return ref
    file=host/'PC-synthetic.etl'
    saved=subprocess.check_output([host/'private_etw.exe',file.resolve()],input=raw,text=False)
    got,side,info=read_etl(file)
    check(not info['lost'] and not side and raw==b''.join(ROW.pack(*x) for x in got),'private ETW roundtrip')
    check(summary(got,side,info)['watch']==ref,'decode from file')
    late=host/'PC-late.etl'
    log=subprocess.check_output([host/'private_etw.exe',late.resolve(),'late'],input=raw[:5*ROW.size])
    boot,extra,stats=read_etl(late)
    check(not stats['lost'] and not extra and boot==rows[:5],'late ETW enable, no subsequent traffic')
    print(log.decode().strip(),'PASS real Windows callback, no subsequent writes')
    report=dict(source='PC only, synthetic WDF calls through a private Windows ETW session',
                lateEnable=dict(records=len(boot),deliveredOnlyByEnable=True,lost=stats['lost']),
                bytesCompared=len(raw),rawEvents=len(rows),distinct=ref['distinct'],duplicates=ref['copies'],
                etw=saved.decode().strip(),decoded=test,etl=info)
    save(host/'roundtrip.json',report)
    print(saved.decode().strip(),'PASS',len(raw),'bytes,',ref['distinct'],'distinct,',ref['copies'],'replayed')
    return ref
if __name__=='__main__':run(Path(sys.argv[1]))
