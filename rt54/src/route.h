/* Fixed TUSB544 routes for this R1. Calls are serialized for one exclusive file.
 * SLLSEZ0E tables 6, 13, 18 and 19. No caller-selected register or payload. */
#pragma once
#include "probe.h"

enum { DP4_CC1=3, DP4_CC2, DP2_CC1, DP2_CC2, LINK_STATUS, LINK_RESTORE, LINK_ALL };
enum { LINK_READY=9, LINK_OBSERVED, LINK_RESTORED, LINK_ROLLED_BACK,
       LINK_DRIFT, LINK_IDLE, LINK_BUSY };
typedef struct {
    Word active, oldCtl, oldAux, ctl, aux;
} Route;

static int WriteChecked(void *bus, BusOperation op, Report *r,
                        Word phase, Byte reg, Word value)
{
    Word check = 0;
    int sent = Exchange(bus, op, r, phase, reg, 1, &value);
    int read = Exchange(bus, op, r, phase, reg, 0, &check);
    return sent && read && check == value;
}

static void RestoreRoute(void *bus, BusOperation op, Route *s, Report *r, int rollback)
{
    if (!s->active) {
        r->result = LINK_IDLE;
        return;
    }
    /* Revert the override first so FLIPSEL still selects the active side.
     * Complete both attempts even when the first write or its readback fails. */
    int a = WriteChecked(bus, op, r, RESTORE, 0x13, s->oldAux);
    int c = WriteChecked(bus, op, r, RESTORE, 0x0a, s->oldCtl);
    if (a && c) {
        s->active = 0;
        r->result = rollback ? LINK_ROLLED_BACK : LINK_RESTORED;
    } else {
        r->result = RESTORE_UNCONFIRMED;
    }
}

static void RunRoute(void *bus, BusOperation op, Route *s, Report *r)
{
    Word cmd=r->test, a=0, b=0, c=0, d=0, aa=0, bb=0;
    if (cmd==LINK_RESTORE) {
        RestoreRoute(bus,op,s,r,0);
        return;
    }
    if (cmd==LINK_ALL) {
        /* SLLSEZ0E 7.6.1 register map. Read only these twelve implemented
         * offsets, and only on the active route's existing connection. */
        static const Byte regs[]={0x0a,0x0b,0x0c,0x10,0x11,0x12,
                                  0x13,0x1b,0x20,0x21,0x22,0x23};
        Word v[sizeof(regs)];
        if (!s->active) {r->result=LINK_IDLE; return;}
        r->result=READ_FAILED;
        for (Word i=0;i<sizeof(regs);i++) {
            if (!Exchange(bus,op,r,SNAPSHOT,regs[i],0,&v[i])) return;
        }
        r->result=(v[0]==s->ctl && v[6]==s->aux) ? LINK_OBSERVED : LINK_DRIFT;
        return;
    }
    if (cmd==LINK_STATUS) {
        if (!s->active) {r->result=LINK_IDLE; return;}
        r->result=READ_FAILED;
        if (!Exchange(bus,op,r,SNAPSHOT,0x0a,0,&a) ||
            !Exchange(bus,op,r,SNAPSHOT,0x13,0,&b) ||
            !Exchange(bus,op,r,SNAPSHOT,0x12,0,&c)) return;
        /* 0x12 is a snoop of SET_POWER_STATE and LANE_COUNT_SET writes, not DPCD data. */
        r->result=(a==s->ctl && b==s->aux) ? LINK_OBSERVED : LINK_DRIFT;
        return;
    }
    if (cmd<DP4_CC1 || cmd>DP2_CC2 || s->active) {r->result=LINK_BUSY; return;}
    r->result=READ_FAILED;
    if (!Exchange(bus,op,r,SNAPSHOT,0x0a,0,&a) ||
        !Exchange(bus,op,r,SNAPSHOT,0x13,0,&b) ||
        !Exchange(bus,op,r,SNAPSHOT,0x22,0,&c) ||
        !Exchange(bus,op,r,SNAPSHOT,0x23,0,&d)) return;
    /* The live Windows baseline on this board. Yield to any other configuration. */
    if (a!=1 || b!=0 || c!=4 || d!=0x23) {r->result=UNEXPECTED_MAP; return;}
    if (!Exchange(bus,op,r,RECHECK,0x0a,0,&aa) ||
        !Exchange(bus,op,r,RECHECK,0x13,0,&bb)) return;
    if (a!=aa || b!=bb) {r->result=SAMPLE_CHANGED; return;}

    int flipped=(cmd==DP4_CC2 || cmd==DP2_CC2);
    /* Match the R1's HPDIN_OVERRIDE on the redriver, leave EQ and USB tuning alone.
     * Host HPD is independently delivered by USB PD and must be observed in ETW. */
    s->oldCtl=a;
    s->oldAux=b;
    s->ctl=(a&0xf0u) | 8u | (flipped ? 4u : 0u) | (cmd<=DP4_CC2 ? 2u : 3u);
    s->aux=(b&0xcfu) | (flipped ? 0x20u : 0x10u);
    s->active=1;
    /* 6 preflight + 4 change/verify + at most 4 rollback transfers fit Report. */
    if (!WriteChecked(bus,op,r,TRIAL,0x0a,s->ctl) ||
        !WriteChecked(bus,op,r,TRIAL,0x13,s->aux)) {
        RestoreRoute(bus,op,s,r,1);
        return;
    }
    r->result=LINK_READY;
}
