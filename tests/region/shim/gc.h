/* Region-test GC shim — put this directory FIRST on the include path for
 * the AddressSanitizer build. It replaces bdwgc with calloc/free so ASan
 * sees every block amc_region.h allocates (Boehm and ASan do not mix
 * well: ASan's fake stacks and shadow memory confuse the conservative
 * scan). Same idea as tests/fuzz/gcshim. The GC-specific tests (object
 * kept alive by a region, collected after release) are skipped in this
 * build: AMC_TEST_NO_GC is defined. */
#ifndef AMC_REGION_TEST_GC_SHIM_H
#define AMC_REGION_TEST_GC_SHIM_H
#include <stdlib.h>
#define AMC_TEST_NO_GC 1
#define GC_INIT()                         ((void) 0)
#define GC_MALLOC(n)                      calloc(1, (n))
#define GC_MALLOC_ATOMIC(n)               malloc(n)
#define GC_MALLOC_UNCOLLECTABLE(n)        calloc(1, (n))
#define GC_FREE(p)                        free(p)
#define GC_gcollect()                     ((void) 0)
#endif
