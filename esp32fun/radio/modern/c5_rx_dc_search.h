/* SPDX-License-Identifier: MIT */
/* Original bounded coordinate search over measured DC means. The caller
 * supplies attributed hardware setters/estimator and retains rollback ownership.
 * Fixed-gain diagnostic only: no gain-table or sensitivity qualification. */
#ifndef FUN_C5_RX_DC_SEARCH_H
#define FUN_C5_RX_DC_SEARCH_H
#include <stdint.h>
typedef struct {
    int (*set)(void *,unsigned,unsigned);
    int (*measure)(void *,int32_t [2]);
    void *context;
} fun_c5_dc_ops;
#define FUN_C5_DC_MAX_STAGES 6u
typedef struct {
    unsigned writes,measurements,stage,axis,complete,restored;
    uint16_t codes[4]; /* coarseI,Q;fineI,Q */
    int32_t low,high,after[2];
    int32_t trace[FUN_C5_DC_MAX_STAGES][2][2];
} fun_c5_dc_search;
static inline uint64_t fun_c5_dc_abs(int32_t v){return v<0?(uint64_t)-(int64_t)v:(uint64_t)v;}
static inline int fun_c5_dc_point(const fun_c5_dc_ops *ops,fun_c5_dc_search *out,
    unsigned index,unsigned code,int32_t mean[2])
{
    int r=ops->set(ops->context,index,code);if(r)return r;
    ++out->writes;r=ops->measure(ops->context,mean);++out->measurements;return r;
}
/* Coarse once, then at most five fine passes for cross-axis coupling. Infer
 * each axis's polarity from endpoints; reject a flat/unbracketed response.
 * Fresh final measurement must satisfy both residuals. A failure restores all
 * original codes; a failed restore returns-4 and the outer owner must remain. */
static inline int fun_c5_rx_dc_search(const fun_c5_dc_ops *ops,const uint16_t original[4],
    unsigned residual,fun_c5_dc_search *out)
{
    if(!ops||!ops->set||!ops->measure||!original||!out||!residual||residual>128u)return -2;
    uint16_t saved[4];
    for(unsigned n=0;n<4;n++){if(original[n]>511u)return -2;saved[n]=original[n];}
    original=saved;
    *out=(fun_c5_dc_search){0};for(unsigned n=0;n<4;n++)out->codes[n]=original[n];
    int r=0;int32_t mean[2]={0};
    for(unsigned stage=0;stage<FUN_C5_DC_MAX_STAGES&&!r;stage++){
      for(unsigned axis=0;axis<2&&!r;axis++){
        out->stage=stage;out->axis=axis;unsigned index=(stage?2u:0u)+axis;
        r=fun_c5_dc_point(ops,out,index,0,mean);if(r)break;
        int32_t left=mean[axis];out->low=left;unsigned best=0;uint64_t error=fun_c5_dc_abs(left);
        r=fun_c5_dc_point(ops,out,index,511,mean);if(r)break;
        int32_t right=mean[axis];out->high=right;
        if(fun_c5_dc_abs(right)<error){best=511;error=fun_c5_dc_abs(right);}
        if(left==right||(left>0&&right>0)||(left<0&&right<0)){r=-5;break;}
        unsigned lo=0,hi=511,rising=right>left;
        for(unsigned step=0;step<9&&hi-lo>1;step++){
            unsigned mid=lo+(hi-lo)/2;r=fun_c5_dc_point(ops,out,index,mid,mean);if(r)break;
            int32_t value=mean[axis];uint64_t absolute=fun_c5_dc_abs(value);
            if(absolute<error){best=mid;error=absolute;}
            if((value>=0)==rising)hi=mid;else lo=mid;
        }
        if(r)break;
        if(!best||best==511){r=-5;break;}
        r=ops->set(ops->context,index,best);++out->writes;
        if(!r)out->codes[index]=(uint16_t)best;
        if(!r){r=ops->measure(ops->context,out->trace[stage][axis]);++out->measurements;}
      }
      if(stage && !r){
        unsigned good=1;
        /* Never accept the bisection's best-looking search observation.
         * Require two fresh measurements after both axes have been set.
         * An outlier triggers an actual new coordinate pass, not a lucky
         * re-read of unchanged trims. The residual criterion is unchanged. */
        for(unsigned n=0;n<2&&!r;++n){
            r=ops->measure(ops->context,mean);++out->measurements;
            out->after[0]=mean[0];out->after[1]=mean[1];
            if(fun_c5_dc_abs(mean[0])>residual||fun_c5_dc_abs(mean[1])>residual)good=0;
        }
        if(!r && good){out->complete=1;return 0;}
      }
    }
    if(!r)r=-5;
    out->restored=1;
    for(unsigned n=0;n<4;n++)if(ops->set(ops->context,n,original[n]))out->restored=0;
    return out->restored?r:-4;
}
#endif
