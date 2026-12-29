/* Shared by the KMDF device and the host fault-injection test. */
#pragma once
typedef unsigned int Word;
typedef unsigned char Byte;

enum { READ_OK, OPEN_FAILED, READ_FAILED, SAMPLE_CHANGED, UNEXPECTED_MAP,
       SNOOP_DISABLED, WRITE_UNCONFIRMED, RESTORE_UNCONFIRMED, ROUNDTRIP_OK };
enum { SNAPSHOT, RECHECK, TRIAL, RESTORE };
typedef struct {
    Word phase, reg, write, data, status, bytes;
} Transfer;
typedef struct {
    Word version, test, low, high, openStatus, result, count;
    Transfer x[14]; /* eight registers + two confirmations + write/read twice */
} Report;
typedef void (*BusOperation)(void *, Transfer *);

static int Exchange(void *bus, BusOperation transfer, Report *r, Word phase,
                    Byte reg, int write, Word *data)
{
    Transfer *x = &r->x[r->count++];
    x->phase = phase;
    x->reg = reg;
    x->write = write;
    x->data = write ? *data : 0;
    transfer(bus, x);
    if (x->status != 0 || x->bytes != 2) return 0;
    if (!write) *data = x->data;
    return 1;
}

/* No value, register number or bus address is supplied by the caller.
 * For SLLSEZ0E table 19, DP3_DISABLE has no lane effect only with bit 7 clear.
 * Restore even after a failed write: a timeout does not prove the byte was lost. */
static void RunProbe(void *bus, BusOperation transfer, Report *r)
{
    static const Byte regs[] = {0x0a, 0x0b, 0x0c, 0x12, 0x13, 0x22, 0x23, 0x10};
    Word v[sizeof(regs)], b, original, candidate, observed = 0, restored = 0;
    Word i;
    int writeOk, changedOk, restoreOk, finalOk;
    r->result = READ_FAILED;
    for (i = 0; i < sizeof(regs); ++i) {
        if (!Exchange(bus, transfer, r, SNAPSHOT, regs[i], 0, &v[i])) return;
    }
    if (!r->test) {
        r->result = READ_OK;
        return;
    }
    original = v[4];
    if ((v[0] & 0xc0) || (v[1] & 0xf0) || (v[2] & 0x80) || (v[3] & 0x80) ||
        (original & 0x40) ||
        /* Reset default or the 0x22/0x23 pair read twice via the R1 stock driver. */
        !(v[6] == 0x23 || (v[5] == 0x04 && v[6] == 0x03))) {
        r->result = UNEXPECTED_MAP;
        return;
    }
    if (original & 0x80) {
        r->result = SNOOP_DISABLED;
        return;
    }
    for (i = 6; i >= 4; i -= 2) {
        if (!Exchange(bus, transfer, r, RECHECK, regs[i], 0, &b)) return;
        if (b != v[i]) {
            r->result = SAMPLE_CHANGED;
            return;
        }
    }
    candidate = original ^ 8;
    writeOk = Exchange(bus, transfer, r, TRIAL, 0x13, 1, &candidate);
    changedOk = writeOk && Exchange(bus, transfer, r, TRIAL, 0x13, 0, &observed);
    restoreOk = Exchange(bus, transfer, r, RESTORE, 0x13, 1, &original);
    finalOk = Exchange(bus, transfer, r, RESTORE, 0x13, 0, &restored);
    if (!restoreOk || !finalOk || restored != original)
        r->result = RESTORE_UNCONFIRMED;
    else if (!changedOk || observed != candidate)
        r->result = WRITE_UNCONFIRMED;
    else
        r->result = ROUNDTRIP_OK;
}
