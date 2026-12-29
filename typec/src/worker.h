/* Called by the passive worker and the short locked observer paths. */
#pragma once
#include "work.h"
static R1_OUTPUT Output;      /* one worker owns the file and the applied state */
static R1_WANT Desired;       /* lock */
static int Scheduled;         /* lock */

static void R1Changed(void){
    R1_WANT next=R1Requested();
    if(R1Current(next,Desired))return;
    unsigned old=Desired.command;
    Desired=next;
    if(!Scheduled && (next.command || old)){
        Scheduled=1;
        R1Queue();
    }
}
static void R1Drain(void){
    for(;;){
        KIRQL k=R1Lock();
        R1_WANT want=Desired;
        unsigned cmd=R1Command(&Output,want);
        if(!cmd){
            Scheduled=0;
            R1Unlock(k);
            return;
        }
        R1Unlock(k);
        if(cmd!=R1_RESTORE){
            if(!R1OpenTarget()){
                R1Done(&Output,want,cmd,0);
                continue;
            }
            k=R1Lock();
            int current=R1Current(want,Desired);
            if(current)R1CommitRoute();
            R1Unlock(k);
            if(!current){
                R1Close();
                continue;
            }
        }
        int ok=R1Send(cmd);
        if(!ok || cmd==R1_RESTORE)R1Close();
        R1Done(&Output,want,cmd,ok);
        /* Re-evaluate after every transfer, even when the command succeeded.
         * A detach during I2C must converge to restore before this item exits. */
    }
}
