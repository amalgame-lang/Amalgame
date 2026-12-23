/* amfuzz GC shim — put this directory FIRST on the include path.
 *
 * With -DAMFUZZ_GC_ARENA, every GC_MALLOC* made while the arena is on
 * becomes a plain calloc() that AddressSanitizer can see (redzones, so a
 * read or write past the end of a GC object is reported), and every such
 * block is freed after each fuzzer execution (amfuzz_after_exec). Nothing
 * a harness execution allocates may survive it — true of the parsers
 * fuzzed here, which keep no global state. Without AMFUZZ_GC_ARENA this
 * header is a pass-through to the real bdwgc <gc.h>. */
#ifndef AMFUZZ_GC_SHIM_H
#define AMFUZZ_GC_SHIM_H
#include_next <gc.h>
#ifdef AMFUZZ_GC_ARENA
#include <stddef.h>
#include <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif
void* amfuzz_gc_malloc(size_t n);
void* amfuzz_gc_realloc(void* p, size_t n);
char* amfuzz_gc_strdup(const char* s);
char* amfuzz_gc_strndup(const char* s, size_t n);
void  amfuzz_gc_free(void* p);
void  amfuzz_gc_arena_enable(void);
#ifdef __cplusplus
}
#endif
#undef GC_MALLOC
#undef GC_MALLOC_ATOMIC
#undef GC_MALLOC_UNCOLLECTABLE
#undef GC_MALLOC_ATOMIC_UNCOLLECTABLE
#undef GC_REALLOC
#undef GC_FREE
#undef GC_STRDUP
#undef GC_STRNDUP
#define GC_MALLOC(n)                      amfuzz_gc_malloc(n)
#define GC_MALLOC_ATOMIC(n)               amfuzz_gc_malloc(n)
#define GC_MALLOC_UNCOLLECTABLE(n)        calloc(1, (n))
#define GC_MALLOC_ATOMIC_UNCOLLECTABLE(n) calloc(1, (n))
#define GC_REALLOC(p, n)                  amfuzz_gc_realloc((p), (n))
#define GC_FREE(p)                        amfuzz_gc_free(p)
#define GC_STRDUP(s)                      amfuzz_gc_strdup(s)
#define GC_STRNDUP(s, n)                  amfuzz_gc_strndup((s), (n))
#define GC_malloc(n)                      amfuzz_gc_malloc(n)
#define GC_malloc_atomic(n)               amfuzz_gc_malloc(n)
#define GC_realloc(p, n)                  amfuzz_gc_realloc((p), (n))
#define GC_strdup(s)                      amfuzz_gc_strdup(s)
#define GC_strndup(s, n)                  amfuzz_gc_strndup((s), (n))
#define GC_free(p)                        amfuzz_gc_free(p)
#endif
#endif
