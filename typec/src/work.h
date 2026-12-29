/* Only the passive worker owns applied. A second lease on the same pins
 * must also restore the saved board state before reapplying. */
#pragma once
typedef struct { unsigned command,epoch; } R1_WANT;
typedef struct { R1_WANT applied; unsigned failed,failedEpoch; } R1_OUTPUT;
enum { R1_RESTORE=8 };
static inline int R1Current(R1_WANT a,R1_WANT b){
    return a.epoch==b.epoch && a.command==b.command;
}
static inline unsigned R1Command(const R1_OUTPUT *o,R1_WANT want){
    if(o->applied.command)return R1Current(o->applied,want)?0:R1_RESTORE;
    if(o->failed && o->failedEpoch==want.epoch)return 0;
    return want.command>=3 && want.command<=6?want.command:0;
}
static inline void R1Done(R1_OUTPUT *o,R1_WANT want,unsigned sent,int ok){
    o->applied.command=0;
    if(!ok){
        o->failed=1;
        o->failedEpoch=want.epoch;
    }else if(sent!=R1_RESTORE){
        o->applied=want;
        o->failed=0;
    }
}
