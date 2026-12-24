// AMM phase 7b, step 1: cost of the per-request region mechanism (provider,
// acquire, 5 allocations, release) vs the same 5 allocations on the GC.
// gcc -O2 -Iruntime tools/amm-proto/micro7b.c -lgc -lpthread -o /tmp/micro7b && /tmp/micro7b 3000000
#include "amc_region.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static AmcRegion* cur;
static void* prov(void){ if(!cur) cur=amc_region_acquire(); return cur; }
volatile void* sink;
int main(int argc,char**argv){
  GC_INIT(); long N=argc>1?atol(argv[1]):5000000; int K=5;
  amc_region_request_fn=prov;
  for(int rep=0;rep<3;rep++){
  double t0=now();
  for(long i=0;i<N;i++){ for(int k=0;k<K;k++){ char*p=GC_MALLOC_ATOMIC(40+k*8); p[0]=1; sink=p; } }
  double t1=now();
  for(long i=0;i<N;i++){ AmcRegion* r=amc_region_request(); for(int k=0;k<K;k++){ char*p=amc_region_alloc_opt(r,40+k*8); p[0]=1; sink=p;} amc_region_release(cur); cur=NULL; }
  double t2=now();
  for(long i=0;i<N;i++){ AmcRegion* r=amc_region_request(); sink=r; amc_region_release(cur); cur=NULL; }
  double t3=now();
  for(long i=0;i<N;i++){ AmcRegion* r=amc_region_request(); sink=r; }
  double t4=now();
  printf("per iteration: gc 5 allocs %.1f ns | region acquire+5 allocs+release %.1f ns | acquire+release, no alloc %.1f ns | provider call only %.1f ns\n",(t1-t0)/N*1e9,(t2-t1)/N*1e9,(t3-t2)/N*1e9,(t4-t3)/N*1e9);
  }
}
