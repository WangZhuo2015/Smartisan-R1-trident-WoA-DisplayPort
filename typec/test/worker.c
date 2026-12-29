#include <assert.h>
#include <stdio.h>
#include "../src/work.h"
static int lock,queued,target,op[12],n,fail,detach;
static R1_WANT goal;
typedef int KIRQL;
static KIRQL R1Lock(void){assert(!lock);lock=1;return 0;}
static void R1Unlock(KIRQL old){assert(lock && !old);lock=0;}
static R1_WANT R1Requested(void){assert(lock);return goal;}
static void R1Queue(void){assert(!queued && lock);queued=1;}
static void disconnect(void);
static int R1OpenTarget(void){
    assert(!lock && !target);
    if(detach==1)disconnect();
    if(fail==1)return 0;
    target=1;return 1;
}
static int R1Send(unsigned cmd){
    assert(!lock && target && n<12);op[n++]=(int)cmd;
    if(detach==2 && cmd!=8)disconnect();
    return cmd==8 ? fail!=3 : fail!=2;
}
static void R1Close(void){assert(!lock);target=0;}
static void R1CommitRoute(void){assert(lock && target);}
#include "../src/worker.h"
static void set(unsigned cmd,unsigned epoch){
    KIRQL k=R1Lock();
    goal=(R1_WANT){cmd,epoch};
    R1Changed();
    R1Unlock(k);
}
static void disconnect(void){set(0,goal.epoch+1);}
static void drain(void){if(queued){queued=0;R1Drain();}assert(!queued && !lock);}
int main(void){
    set(4,1);set(4,1);disconnect();drain();
    assert(!n && !target);
    detach=1;set(4,3);drain();assert(!n && !target);
    detach=2;set(4,5);drain();
    assert(n==2 && op[0]==4 && op[1]==8 && !target);
    detach=0;set(3,7);drain();assert(n==3 && target);
    set(3,7);assert(!queued);
    set(4,8);drain();assert(n==5 && op[3]==8 && op[4]==4);
    fail=3;set(5,9);drain();assert(n==6 && !target);
    fail=1;set(5,10);drain();assert(n==6 && !target);
    fail=2;set(5,11);drain();assert(n==7 && !target);
    fail=0;set(5,11);drain();assert(n==7);
    set(6,12);drain();assert(n==8 && target);
    disconnect();drain();assert(n==9 && op[8]==8 && !target);
    puts("PASS real worker: coalescing, stale open, mid-write detach, IO failures, release");
    return 0;
}
