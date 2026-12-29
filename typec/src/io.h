/* Fixed output format of the existing R1T544 v3 file, not a register API. */
#pragma once
typedef struct {
    ULONG version,test,low,high,openStatus,result,count;
    struct {ULONG phase,reg,write,data,status,bytes;} x[14];
} R1_REPORT;
C_ASSERT(sizeof(R1_REPORT)==364);
static int R1ReportOK(const R1_REPORT *r,SIZE_T bytes,unsigned cmd){
    if(bytes!=sizeof(*r) || r->version!=3 || r->test!=cmd || r->openStatus)return 0;
    unsigned ctl=1,aux=0,n=0;
    if(cmd==8){
        if(r->result!=11 || r->count!=4)return 0;
    }else{
        if(cmd<3 || cmd>6 || r->result!=9 || r->count!=10)return 0;
        n=6;
        ctl=(cmd<5?10u:11u)+((cmd&1)?0u:4u);
        aux=(cmd&1)?16u:32u;
    }
    for(unsigned i=0;i<r->count;i++)
        if(r->x[i].status || r->x[i].bytes!=2)return 0;
    for(unsigned i=n;i<n+4;i++){
        int isCtl=(cmd==8)?(i>=n+2):(i<n+2);
        if(r->x[i].write!=1u-(i&1) || r->x[i].reg!=(isCtl?10u:19u) ||
           r->x[i].data!=(isCtl?ctl:aux))return 0;
    }
    return 1;
}
