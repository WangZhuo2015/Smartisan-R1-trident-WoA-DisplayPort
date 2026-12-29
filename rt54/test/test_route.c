#include <assert.h>
#include <stdio.h>
#include "../src/route.h"

typedef struct {
    Byte mem[256];
    unsigned n, writes, fault, mode;
} Bus;
static Bus baseline(void){
    Bus b={.mem={[10]=1,[34]=4,[35]=35}};
    return b;
}
static void sim(void *param, Transfer *x){
    Bus *b=param;
    int fault=(++b->n==b->fault);
    assert(x->reg<256 && b->n<=14);
    if(x->write){
        ++b->writes;
        assert(x->reg==10 || x->reg==19);
        assert(x->phase==TRIAL || x->phase==RESTORE);
        if(!fault || b->mode!=3) b->mem[x->reg]=(Byte)x->data;
    } else {
        x->data=b->mem[x->reg] ^ (fault && b->mode==2);
    }
    x->status=fault && b->mode==0 ? 0xc00000b5u : 0;
    x->bytes=fault && b->mode==1 ? 1 : 2;
}
static unsigned count;
static Word call(Bus *b,Route *s,Word cmd){
    Report r={.version=3,.test=cmd};
    b->n=0;
    b->writes=0;
    RunRoute(b,sim,s,&r);
    assert(r.count==b->n && r.count<=14);
    ++count;
    return r.result;
}
static void original(Bus *b,Route *s){
    assert(!s->active && b->mem[10]==1 && b->mem[19]==0);
}
int main(void){
    for(Word cmd=3;cmd<=6;cmd++){
        const Byte c[]={10,14,11,15};
        const Byte a[]={16,32,16,32};
        Bus b=baseline();Route s={0};
        assert(call(&b,&s,LINK_RESTORE)==LINK_IDLE && !b.n);
        assert(call(&b,&s,LINK_ALL)==LINK_IDLE && !b.n);
        assert(call(&b,&s,cmd)==LINK_READY && b.writes==2 && s.active);
        assert(s.ctl==c[cmd-3] && s.aux==a[cmd-3]);
        assert(call(&b,&s,cmd)==LINK_BUSY && !b.n);
        {
            const Byte regs[]={10,11,12,16,17,18,19,27,32,33,34,35};
            Report q={.version=3,.test=LINK_ALL};
            RunRoute(&b,sim,&s,&q);
            assert(q.result==LINK_OBSERVED && q.count==12 && b.n==12 && !b.writes);
            for(Word j=0;j<12;j++){
                assert(!q.x[j].write && q.x[j].reg==regs[j] && q.x[j].data==b.mem[regs[j]]);
                for(Word mode=0;mode<=1;mode++){
                    b.fault=j+1;b.mode=mode;
                    assert(call(&b,&s,LINK_ALL)==READ_FAILED && b.n==j+1 && !b.writes && s.active);
                }
            }
            b.fault=0;
        }
        for(int lane=0;lane<128;lane++){
            b.mem[18]=(Byte)lane;
            assert(call(&b,&s,LINK_STATUS)==LINK_OBSERVED && b.writes==0);
        }
        b.mem[19]^=0x10;
        assert(call(&b,&s,LINK_ALL)==LINK_DRIFT && b.n==12 && !b.writes);
        assert(call(&b,&s,LINK_STATUS)==LINK_DRIFT && b.writes==0);
        assert(call(&b,&s,LINK_RESTORE)==LINK_RESTORED && b.writes==2);
        original(&b,&s);
        for(Word i=1;i<=10;i++){
            for(Word mode=0;mode<4;mode++){
                if((mode==2&&(i==7||i==9)) || (mode==3&&i!=7&&i!=9))continue;
                b=baseline();b.mode=mode;b.fault=i;
                Word result=call(&b,&s,cmd);
                if(i<=6)assert(!b.writes && (result==READ_FAILED||result==UNEXPECTED_MAP||result==SAMPLE_CHANGED));
                else assert(result==LINK_ROLLED_BACK);
                original(&b,&s);
            }
        }
        for(Word i=1;i<=4;i++)for(Word mode=0;mode<4;mode++){
            if((mode==2&&(i%2)) || (mode==3&&!(i%2)))continue;
            b=baseline();
            assert(call(&b,&s,cmd)==LINK_READY);
            b.mode=mode;b.fault=i;
            assert(call(&b,&s,LINK_RESTORE)==RESTORE_UNCONFIRMED && b.writes==2 && s.active);
            b.fault=0;
            assert(call(&b,&s,LINK_RESTORE)==LINK_RESTORED);
            original(&b,&s);
        }
        for(int i=0;i<256;i++){
            b=baseline();b.mem[19]=(Byte)i;
            if(i) assert(call(&b,&s,cmd)==UNEXPECTED_MAP && !b.writes);
            b=baseline();b.mem[10]=(Byte)i;
            if(i!=1)assert(call(&b,&s,cmd)==UNEXPECTED_MAP && !b.writes);
        }
    }
    Bus b=baseline();Report probe={0};
    RunProbe(&b,sim,&probe);
    assert(probe.result==READ_OK && probe.count==8);
    printf("%u fixed-route calls passed including rollback, dropped writes and short transfers\n",count);
    return 0;
}
