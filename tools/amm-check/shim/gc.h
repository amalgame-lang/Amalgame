/* AMM phase 4 ASan shim — put this directory FIRST on the include path.
 *
 * Generated programs allocate through bdwgc; AddressSanitizer cannot see
 * inside the collector's heap. This header keeps the real <gc.h> but turns
 * every GC allocation into calloc/realloc/free, never collected (fine for
 * short test programs, run with detect_leaks=0). Region blocks
 * (GC_MALLOC_UNCOLLECTABLE in amc_region.h) become plain heap blocks, so
 * the ASan poisoning of amc_region.h reports any read of a released
 * region. Same idea as tests/fuzz/gcshim and tests/region/shim. */
#ifndef AMC_AMM_CHECK_GC_SHIM_H
#define AMC_AMM_CHECK_GC_SHIM_H
#include_next <gc.h>
#include <stdlib.h>
#include <string.h>
#undef GC_MALLOC
#undef GC_MALLOC_ATOMIC
#undef GC_MALLOC_UNCOLLECTABLE
#undef GC_MALLOC_ATOMIC_UNCOLLECTABLE
#undef GC_REALLOC
#undef GC_FREE
#undef GC_STRDUP
#undef GC_STRNDUP
#define GC_MALLOC(n)                      calloc(1, (n))
#define GC_MALLOC_ATOMIC(n)               calloc(1, (n))
#define GC_MALLOC_UNCOLLECTABLE(n)        calloc(1, (n))
#define GC_MALLOC_ATOMIC_UNCOLLECTABLE(n) calloc(1, (n))
#define GC_REALLOC(p, n)                  realloc((p), (n))
#define GC_FREE(p)                        free(p)
#define GC_STRDUP(s)                      strdup(s)
#define GC_STRNDUP(s, n)                  strndup((s), (n))
#define GC_malloc(n)                      calloc(1, (n))
#define GC_malloc_atomic(n)               calloc(1, (n))
#define GC_realloc(p, n)                  realloc((p), (n))
#define GC_strdup(s)                      strdup(s)
#define GC_free(p)                        free(p)
#endif
