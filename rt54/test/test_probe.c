#include <assert.h>
#include <stdio.h>
#include "../src/probe.h"
typedef struct {
    Byte mem[256];
    int faultAt, shortAt, wrongAt, dropAt, num, writes;
} Mock;

static void simulate(void *data, Transfer *x)
{
    Mock *m = data;
    int at = ++m->num;
    if (x->write) {
        m->writes++;
        assert(x->reg == 0x13);
        assert(x->phase == TRIAL || x->phase == RESTORE);
        assert(x->data <= 0xffu);
        if (at != m->dropAt) m->mem[x->reg] = (Byte)x->data;
    } else {
        x->data = m->mem[x->reg] ^ (m->wrongAt == at);
    }
    x->bytes = at == m->shortAt ? 1 : 2;
    x->status = at == m->faultAt ? 0xc00000b5u : 0;
}

static int total;
static void check(Mock m, Word test, Word result, int writes)
{
    Byte orig = m.mem[0x13];
    Report r = { .version = 2, .test = test };
    RunProbe(&m, simulate, &r);
    assert(r.result == result);
    assert(m.writes == writes);
    assert(r.count == (Word)m.num && r.count <= 14);
    if (writes) {
        assert(r.x[10].data == (orig ^ 8u));
        assert(r.x[r.count - 2].phase == RESTORE);
        assert(r.x[r.count - 2].data == orig);
        assert(r.x[r.count - 1].phase == RESTORE);
        assert(!r.x[r.count - 1].write);
        if (result != RESTORE_UNCONFIRMED) assert(m.mem[0x13] == orig);
    }
    total++;
}

int main(void)
{
    Mock m = { .mem = { [0xa]=1, [0x22]=4, [0x23]=0x23 } };
    check(m, 0, READ_OK, 0);
    for (int v = 0; v < 256; ++v) {
        Mock a = m;
        a.mem[0x13] = (Byte)v;
        check(a, 1, v & 0x40 ? UNEXPECTED_MAP : v & 0x80 ? SNOOP_DISABLED : ROUNDTRIP_OK, v & 0xc0 ? 0 : 2);
    }
    for (int i = 1; i <= 14; ++i) {
        Mock a = m, b = m;
        a.faultAt = b.shortAt = i;
        Word result = i < 11 ? READ_FAILED : i < 13 ? WRITE_UNCONFIRMED : RESTORE_UNCONFIRMED;
        check(a, 1, result, i < 11 ? 0 : 2);
        check(b, 1, result, i < 11 ? 0 : 2);
    }
    for (int i = 9; i <= 10; ++i) {
        Mock a = m;
        a.wrongAt = i;
        check(a, 1, SAMPLE_CHANGED, 0);
    }
    for (int i = 11; i <= 14; ++i) {
        Mock a = m;
        a.wrongAt = a.dropAt = i;
        check(a, 1, i < 13 ? WRITE_UNCONFIRMED : RESTORE_UNCONFIRMED, 2);
    }
    m.mem[0x23] = 3;
    m.mem[0xa] = 0x19;
    m.mem[0xc] = 0x60;
    m.mem[0x10] = 0xdd;
    m.mem[0x13] = 0x10;
    check(m, 1, ROUNDTRIP_OK, 2);
    m.mem[0x22] = 0;
    check(m, 1, UNEXPECTED_MAP, 0);
    m.mem[0x23] = 0;
    check(m, 1, UNEXPECTED_MAP, 0);
    puts("Snapshot, map guards, all DP4 values, timeouts, short I/O, lost writes, incorrect reads");
    printf("%d simulated cases passed.\n", total);
    return 0;
}
