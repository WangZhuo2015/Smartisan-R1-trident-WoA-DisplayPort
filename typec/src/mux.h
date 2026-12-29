/* R1 TCPCI -> RT54. No Windows or ETW dependencies in the protocol parser. */
#pragma once
typedef unsigned char R1_U8;
typedef unsigned int R1_U32;
enum { R1_NORMAL, R1_WAITING_HOST, R1_ACK_EXPIRED };
typedef struct {
    unsigned side,tcpc,mux,slot,wait,pending,active;
    unsigned swap,swapReady,openInSwap,epoch;
    unsigned host,awaitHost,hold,wasDp;
    unsigned hpd,handoff;
    R1_U8 tx[31];
    unsigned size;
} R1_MUX;
static inline unsigned R1Desired(const R1_MUX *m){
    return (m->hold || m->awaitHost || m->handoff==R1_ACK_EXPIRED)?0:m->active;
}
/* The passive worker calls this under the same lock as R1Pd, at its
 * final validation before I/O. From here a transfer can be in flight. */
static inline void R1Committing(R1_MUX *m){
    if(m->handoff==R1_WAITING_HOST)m->handoff=R1_NORMAL;
}
static inline void R1CancelTx(R1_MUX *m){m->size=m->wait=m->pending=0;}
static inline void R1LoseLink(R1_MUX *m){
    R1CancelTx(m);
    m->slot=m->active=m->mux=0;
    m->hpd=m->handoff=0;
    m->swap=m->swapReady=m->openInSwap=0;
    ++m->epoch;
}
/* A DP Configure request can switch back to USB without Exit Mode. */
static inline void R1UsbOnly(R1_MUX *m){
    unsigned entered=m->slot;
    R1LoseLink(m);
    m->slot=entered;
}
/* The PMIC can outlive a USB-C driver instance. Do not let the new
 * instance apply stale display state on an already occupied connector. */
static inline void R1Stop(R1_MUX *m){
    if(m->slot || m->wasDp || m->pending)m->hold=1;
    R1LoseLink(m);
    m->side=m->tcpc=0;
    if(m->host || m->wasDp)m->awaitHost=1;
}
/* One integrated host. Require a new arrival across a host or DP detach,
 * even if the old host notification was lost. Hub sleep is not removal.
 * This is the board host, not a peripheral, monitor or USB hub. */
static inline void R1Host(R1_MUX *m,unsigned present){
    if(m->host==present)return;
    m->host=present;
    if(present){
        m->awaitHost=(m->side==0);
    }else{
        if(!m->awaitHost && m->active)R1Stop(m);
        m->awaitHost=1;
    }
}
static inline void R1Cc(R1_MUX *m,unsigned v){
    unsigned a=v&3,b=(v>>2)&3,side=0;
    if(!(v&0xe0)){
        if(v&16)side=(a && !b)?1:(!a && b)?2:0;
        else side=(a==2 && b<=1)?1:(b==2 && a<=1)?2:0;
    }
    /* A successful PR_Swap can briefly report Open/Open while VBUS
     * changes hands. Only an accepted swap on this active attachment
     * can bridge that gap. Never carry it through looking for a new CC. */
    if(!side && !(v&~16u) && m->active && m->swap>=3){
        m->openInSwap=1;
        return;
    }
    if(!side || side!=m->side){
        if(!side || m->side){
            if(m->host || m->wasDp)m->awaitHost=1;
            m->hold=m->wasDp=0;
        }
        R1LoseLink(m);
        m->tcpc=0;
    }else if(m->swap>=3 && (m->openInSwap || m->swapReady==3)){
        m->swap=m->swapReady=m->openInSwap=0;
    }
    m->side=side;
}
static inline unsigned R1Word(const R1_U8 *p){
    return p[0]|((unsigned)p[1]<<8)|((unsigned)p[2]<<16)|((unsigned)p[3]<<24);
}
/* h begins with the PD header. Only SOP structured DP VDMs for the
 * local display source. Match the mode position and the command. */
static inline void R1Pd(R1_MUX *m,int rx,const R1_U8 *h,unsigned n){
    if(n<2 || (h[1]&128) || n!=2u+4u*(h[1]>>4))return;
    if(n==2){
        unsigned op=h[0]&31,from=rx?2u:1u;
        if(op==10 && m->active){m->swap=from;m->swapReady=0;}
        if(op==3 && m->swap==3u-from)m->swap+=2;
        if(op==6 && m->swap>=3)m->swapReady|=from;
        if(op==4 || op==12 || op==13){
            if(m->openInSwap)R1LoseLink(m);
            m->swap=m->swapReady=0;
            if(op==13)R1CancelTx(m);
        }
        return;
    }
    if((h[0]&31)!=15 || ((h[0]>>5)&1u)!=(rx?0u:1u))return;
    unsigned v=R1Word(h+2),pos=(v>>8)&7,op=v&31,reply=(v>>6)&3;
    if((v&0xffff8020u)!=0xff018000u || !pos)return;
    if(op==5 && n==6 && (pos==m->slot || pos==7)){
        if(!reply && rx)R1LoseLink(m);
        else if(!reply)m->wait=v&0x71fu;
        else if(rx && reply==1 && m->wait==(v&0x71fu))R1LoseLink(m);
        return;
    }
    if(pos==7)return;
    /* Only an ACK deferred for Host turnover can expire here. The wait
     * includes dispatch latency and target open. A live route survives
     * HPD changes. A fresh Configure after turnover is eligible even
     * if HPD was already high. */
    if(rx && pos==m->slot && n==10 &&
       ((op==6 && !reply) || (op==16 && reply==1))){
        m->hpd=(R1Word(h+6)>>7)&1u;
        if(m->hpd && m->handoff==R1_WAITING_HOST)m->handoff=R1_ACK_EXPIRED;
        return;
    }
    if(!rx && !reply){
        if(op==4 && n==6){
            if(!m->side || m->side!=m->tcpc)return;
            /* Entering again without Exit, a reset or a real detach cannot
             * authorize a second route. A port rebuild may have overtaken
             * release of the old interface. Do not infer a fresh cable. */
            if(m->slot){R1Stop(m);return;}
            m->wait=v&0x71fu;return;
        }
        if(op!=17 || n!=10 || m->slot!=pos)return;
        unsigned cfg=R1Word(h+6),pin=(cfg>>8)&255;
        if(!cfg){
            m->pending=0;
            m->wait=v&0x71fu;
            return;
        }
        /* DP signalling. C/E are four lanes. D and the legacy F assignment
         * are two DP lanes plus USB. Never choose the assignment ourselves. */
        unsigned mixed=pin==8 || pin==32;
        if((cfg&0xffff00ffu)!=6 || (!mixed && pin!=4 && pin!=16))return;
        if(!m->side || m->side!=m->tcpc ||
           m->mux!=(2u+4u*(mixed?3u:2u)+m->side-1u))return;
        m->wait=v&0x71fu;
        m->pending=(mixed?4u:2u)+m->side;
    }else if(rx && reply && m->wait==(v&0x71fu)){
        m->wait=0;
        if(reply==1 && n==6){
            if(op==4)m->slot=pos;
            if(op==17){
                if(!m->pending)R1UsbOnly(m);
                else{
                    m->active=m->pending;
                    m->handoff=!m->awaitHost?R1_NORMAL:(m->hpd?R1_ACK_EXPIRED:R1_WAITING_HOST);
                    m->wasDp=1;
                }
            }
        }
        m->pending=0;
    }
}
static inline void R1Received(R1_MUX *m,const R1_U8 *b,unsigned n){
    if(n<4 || b[0]+1u!=n || b[1]!=0)return;
    R1Pd(m,1,b+2,n-2);
}
static inline void R1Written(R1_MUX *m,unsigned r,const R1_U8 *b,unsigned n){
    if(r==0x19 && n==1){
        unsigned side=(b[0]&1)+1u;
        if(m->tcpc && m->tcpc!=side)R1LoseLink(m);
        m->tcpc=side;
    }
    if(r==0x18 && n==1){
        unsigned mode=b[0]&15;
        if((b[0]&0x8e)==6){R1UsbOnly(m);return;}
        if((b[0]&0x8a)!=0x0a){R1LoseLink(m);return;}
        if(m->mux && m->mux!=mode){
            m->pending=m->active=m->wait=0;
            ++m->epoch;
        }
        m->mux=mode;
    }
    if(r==0x51){
        R1CancelTx(m);
        if(n>=3 && n<=sizeof m->tx && b[0]+1u==n){
            for(unsigned i=0;i<n;i++)m->tx[i]=b[i];
            m->size=n;
        }
    }
    if(r==0x50 && n==1){
        unsigned size=m->size;
        m->size=0;
        if((b[0]&7)==5)R1LoseLink(m);
        if((b[0]&7)==0 && size)R1Pd(m,0,m->tx+1,size-1);
    }
}
/* Passive observation of completed TCPCI register transactions. A failing
 * PMIC operation cannot arm a route. Index 0x1d reads are snapshots. */
static inline void R1Transfer(R1_MUX *m,int write,unsigned r,
                              const R1_U8 *data,unsigned n,int ok){
    if(write && (r==0x18 || r==0x19 || r==0x50 || r==0x51)){
        if(!ok || !data || !n || (r!=0x51 && n!=1)){
            if(r==0x18 || r==0x19)R1LoseLink(m);
            R1CancelTx(m);
        }else R1Written(m,r,data,n);
    }
    if(!write && r==0x1d && ok && n==1 && data && !m->hold)R1Cc(m,data[0]);
}
