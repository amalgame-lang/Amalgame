/* Second translation unit for test_region.c: amc_region.h is included by
 * every generated .c file and package object, so its thread-local state
 * must be one symbol per program (weak), not one copy per file. */
#define GC_THREADS 1
#include "amc_region.h"

void* tu2_alloc(size_t n) { return AMC_ALLOC(n); }
AmcRegion* tu2_current(void) { return amc_region_current_get(); }
void* tu2_tls_address(void) { return (void*) &amc_region_tls; }
