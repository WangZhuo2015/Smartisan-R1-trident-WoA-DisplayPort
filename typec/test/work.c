/* A TCPCI request can complete and the controller can disappear while
 * RT54 is still in its first I2C transfer. No display hardware required. */
#include <assert.h>
#include <stdio.h>
#include "../src/work.h"
int main(void){
    R1_OUTPUT a={0};
    R1_WANT first={4,11},later={4,12},none={0,12};
    assert(R1Command(&a,first)==4);
    assert(!R1Current(first,later));
    assert(!R1Current(first,none));
    R1Done(&a,first,4,1);
    assert(!R1Command(&a,first));
    assert(R1Command(&a,later)==8 && R1Command(&a,none)==8);
    R1Done(&a,later,8,1);
    assert(R1Command(&a,later)==4);
    R1Done(&a,later,4,0);
    assert(!R1Command(&a,later));
    assert(R1Command(&a,first)==4);
    R1Done(&a,first,4,1);
    R1Done(&a,later,8,0);
    assert(!R1Command(&a,later));
    assert(!R1Command(&a,none));
    puts("PASS superseded, disconnect, restore-before-reapply, failure suppression");
    return 0;
}
