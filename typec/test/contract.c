#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../src/mux.h"

/* Bytes derived from TCPCI tables and a successful negotiation. These
 * are the USB PD wire layouts, not the WPP trace record layouts. */
static void writeReg(R1_MUX *m,unsigned reg,unsigned v) {
    R1_U8 data=(R1_U8)v;
    R1Written(m,reg,&data,1);
}
static void transmit(R1_MUX *m,const R1_U8 *b,unsigned n){
    R1Written(m,0x51,b,n);
    writeReg(m,0x50,0x30);
}
static const R1_U8 enter[]={6,0x6f,0x1d,4,0x81,1,0xff};
static const R1_U8 entered[]={7,0,0x4f,0x18,0x44,0x81,1,0xff};
static const R1_U8 config[]={10,0x6f,0x21,0x11,0x81,1,0xff,6,4,0,0};
static const R1_U8 confirmed[]={7,0,0x4f,0x1c,0x51,0x81,1,0xff};
static R1_MUX first_video(void){
    R1_MUX m={0};
    R1Cc(&m,9);
    writeReg(&m,0x19,1);
    transmit(&m,enter,sizeof enter);
    R1Received(&m,entered,sizeof entered);
    writeReg(&m,0x18,11);
    transmit(&m,config,sizeof config);
    assert(R1Desired(&m)==0);
    R1Received(&m,confirmed,sizeof confirmed);
    assert(R1Desired(&m)==4); /* v3 DP4_CC2, observed in both successful runs */
    return m;
}
static void replacements(void){
    static const R1_U8 exit[]={6,0x6f,0x1d,5,0x81,1,0xff};
    static const R1_U8 exited[]={7,0,0x4f,0x18,0x45,0x81,1,0xff};
    R1_MUX m=first_video();
    transmit(&m,exit,sizeof exit);
    R1Received(&m,exited,sizeof exited);
    assert(!R1Desired(&m));
    m=first_video();writeReg(&m,0x18,0x67);assert(!R1Desired(&m)); /* USB */
    m=first_video();writeReg(&m,0x18,0xeb);assert(!R1Desired(&m)); /* high-Z */
    m=first_video();writeReg(&m,0x19,0);assert(!R1Desired(&m));
    m=first_video();writeReg(&m,0x50,5);assert(!R1Desired(&m));
    m=first_video();R1Stop(&m);assert(!R1Desired(&m));
}
static void protocols(void){
    static const R1_U8 pin[]={4,8,16,32};
    static const R1_U8 out[]={0x6a,0x6e,0x6a,0x6e};
    static const unsigned result[4][2]={{3,4},{5,6},{3,4},{5,6}};
    unsigned tested=0;
    for(unsigned i=0;i<4;i++)for(unsigned flip=0;flip<=1;flip++){
        for(unsigned fault=0;fault<=15;fault++){
            R1_MUX m={0};
            R1_U8 q[sizeof config],a[sizeof confirmed];
            memcpy(q,config,sizeof config);
            memcpy(a,confirmed,sizeof confirmed);
            q[8]=pin[i];
            R1Cc(&m,flip?28:19);
            writeReg(&m,0x19,fault==1?1u-flip:flip);
            transmit(&m,enter,sizeof enter);
            if(fault!=2)R1Received(&m,entered,sizeof entered);
            writeReg(&m,0x18,(out[i]|flip)^(fault==3?4u:0u));
            if(fault==4)q[8]=12;
            if(fault==5)q[7]=5;
            if(fault==6)q[5]=0;
            if(fault==7)q[10]=1;
            if(fault==8)q[0]--;
            if(fault==9)q[1]&=0xdf;
            transmit(&m,q,sizeof q);
            if(fault==10)a[1]=1;
            if(fault==11)a[5]=0x82;
            if(fault==12)a[4]=0x91;
            if(fault==13)a[4]=0xd1;
            if(fault==14)a[0]--;
            if(fault==15)R1Cc(&m,0);
            assert(!R1Desired(&m));
            R1Received(&m,a,sizeof a);
            assert(R1Desired(&m)==(fault?0:result[i][flip]));
            tested++;
        }
    }
    printf("PASS %u lane, orientation and invalid PD cases\n",tested);
}
static void lifetimes(void){
    R1_MUX m=first_video();
    R1Host(&m,1);
    /* Early removal notification alone does not promise endpoint drain. */
    R1Host(&m,0);
    R1Cc(&m,0);
    R1Cc(&m,9);
    writeReg(&m,0x19,1);
    transmit(&m,enter,sizeof enter);
    R1Received(&m,entered,sizeof entered);
    writeReg(&m,0x18,0x6b);
    transmit(&m,config,sizeof config);
    R1Received(&m,confirmed,sizeof confirmed);
    assert(!R1Desired(&m));
    R1Host(&m,1);
    assert(R1Desired(&m)==4);
    /* The mux can be disabled before the port is actually released. */
    writeReg(&m,0x18,0x60);
    R1Stop(&m);
    R1Host(&m,0);
    R1Cc(&m,9);
    writeReg(&m,0x19,1);
    transmit(&m,enter,sizeof enter);
    R1Received(&m,entered,sizeof entered);
    writeReg(&m,0x18,0x6b);
    transmit(&m,config,sizeof config);
    R1Received(&m,confirmed,sizeof confirmed);
    R1Host(&m,1);
    assert(!R1Desired(&m));
}
static void canceled(void){
    for(unsigned fault=0;fault<3;fault++){
        R1_MUX m={0};
        R1Cc(&m,9);
        writeReg(&m,0x19,1);
        transmit(&m,enter,sizeof enter);
        R1Received(&m,entered,sizeof entered);
        writeReg(&m,0x18,0x6b);
        transmit(&m,config,sizeof config);
        if(fault==0){
            const R1_U8 bad[]={10,0x6f,0x21,0x11,0x81,1,0xff,6,12,0,0};
            transmit(&m,bad,sizeof bad);
        }else if(fault==1){
            const R1_U8 status[]={10,0x6f,0x2f,0x10,0x81,1,0xff,1,0,0,0};
            transmit(&m,status,sizeof status);
        }else{
            const R1_U8 reset[]={3,0,0x4d,0};
            R1Received(&m,reset,sizeof reset);
        }
        R1Received(&m,confirmed,sizeof confirmed);
        assert(!R1Desired(&m));
    }
}
static void usb_only(void){
    R1_MUX m=first_video();
    R1_U8 usb[]={10,0x6f,0x21,0x11,0x81,1,0xff,0,0,0,0};
    R1_U8 reject[]={7,0,0x4f,0x1c,0x91,0x81,1,0xff};
    transmit(&m,usb,sizeof usb);
    assert(R1Desired(&m)==4);
    R1Received(&m,reject,sizeof reject);
    assert(R1Desired(&m)==4);
    transmit(&m,usb,sizeof usb);
    R1Received(&m,confirmed,sizeof confirmed);
    assert(!R1Desired(&m));
    writeReg(&m,0x18,0x67);
    writeReg(&m,0x18,0x6b);
    transmit(&m,config,sizeof config);
    assert(!R1Desired(&m));
    R1Received(&m,confirmed,sizeof confirmed);
    assert(R1Desired(&m)==4);
}
static void deferred_hpd(void){
    static const R1_U8 high[]={11,0,0x4f,0x2e,0x06,0x81,1,0xff,0x8a,0,0,0};
    static const R1_U8 low[]={11,0,0x4f,0x2e,0x06,0x81,1,0xff,0x0a,0,0,0};
    R1_MUX active=first_video();
    R1Received(&active,high,sizeof high);
    R1Received(&active,low,sizeof low);
    R1Received(&active,high,sizeof high);
    assert(R1Desired(&active)==4);
    unsigned tests=0;
    for(unsigned i=0;i<=12;i++){
        R1_MUX m={0};
        R1_U8 event[sizeof high];
        memcpy(event,high,sizeof high);
        if(i==1 || i==11)event[4]=0x50;    /* DP Status ACK */
        if(i==2)event[4]=0x46;              /* invalid Attention response */
        if(i==3)event[8]=0x0a;              /* HPD low */
        if(i==4)event[5]=0x82;              /* other mode */
        if(i==5)event[6]=2;                 /* other SVID */
        if(i==6)event[1]=1;                 /* cable SOP */
        if(i==7)event[2]|=32;               /* wrong data role */
        if(i==8)event[0]=7;                 /* truncated */
        if(i==9)event[5]&=0x7f;             /* unstructured */
        if(i==10)event[4]=0x90;             /* DP Status NAK */
        if(i!=12)R1Host(&m,1);
        R1Cc(&m,9);writeReg(&m,0x19,1);
        transmit(&m,enter,sizeof enter);R1Received(&m,entered,sizeof entered);
        if(i>=11)R1Received(&m,event,sizeof event);
        writeReg(&m,0x18,0x6b);
        transmit(&m,config,sizeof config);R1Received(&m,confirmed,sizeof confirmed);
        if(i==12){
            /* Ready receiver with HPD already asserted is legal. */
            assert(R1Desired(&m)==4);
        }else{
            assert(!R1Desired(&m));
            if(i<11)R1Received(&m,event,sizeof event);
            R1Received(&m,low,sizeof low);
            R1Host(&m,0);R1Host(&m,1);
            int expired=i==0 || i==1 || i==11;
            assert(R1Desired(&m)==(expired?0u:4u));
            if(expired){
                /* Low, duplicate ACK, repeat Host and HPD IRQ cannot rearm. */
                R1Received(&m,confirmed,sizeof confirmed);
                R1Host(&m,1);
                event[9]=1;R1Received(&m,event,sizeof event);
                assert(!R1Desired(&m));
                transmit(&m,config,sizeof config);
                assert(!R1Desired(&m));
                R1Received(&m,confirmed,sizeof confirmed);
                assert(R1Desired(&m)==4);
            }
        }
        tests++;
    }
    printf("PASS %u deferred HPD, active signal and fresh negotiation cases\n",tests);
}
int main(void){
    deferred_hpd();
    usb_only();
    canceled();
    lifetimes();
    protocols();
    replacements();
    R1_MUX m=first_video();
    const R1_U8 pr[]={3,0,0x4a,0x0e},accept[]={2,0x63,3},ps[]={2,0x66,4};
    const R1_U8 ready[]={3,0,0x46,1};
    R1Received(&m,pr,sizeof pr);
    transmit(&m,accept,sizeof accept);
    transmit(&m,ps,sizeof ps);
    R1Cc(&m,0);
    assert(R1Desired(&m)==4);
    R1Received(&m,ready,sizeof ready);
    R1Cc(&m,24);
    assert(R1Desired(&m)==4);
    R1Cc(&m,16);
    assert(R1Desired(&m)==0);
    puts("PASS first-video, swap, physical disconnect");
    return 0;
}
