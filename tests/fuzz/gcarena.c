/* amfuzz GC arena — see gcshim/gc.h. Compile without the shim's macros
 * (this file calls the real libc allocator). */
#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

static void** blocks; static size_t nblocks, capblocks;
static int arena_on;

void amfuzz_gc_arena_enable(void) { arena_on = 1; }

static void track(void* p) {
    if (!arena_on || !p) return;
    if (nblocks == capblocks) {
        capblocks = capblocks ? capblocks * 2 : 4096;
        blocks = (void**)realloc(blocks, capblocks * sizeof(void*));
    }
    blocks[nblocks++] = p;
}

void* amfuzz_gc_malloc(size_t n) {
    void* p = calloc(1, n ? n : 1);
    track(p);
    return p;
}

void* amfuzz_gc_realloc(void* old, size_t n) {
    void* p = amfuzz_gc_malloc(n);
    if (old) {
        size_t o = malloc_usable_size(old);
        memcpy(p, old, o < n ? o : n);
    }
    return p;   /* the old block stays valid until the arena is reset */
}

char* amfuzz_gc_strdup(const char* s) {
    size_t n = strlen(s);
    char* p = (char*)amfuzz_gc_malloc(n + 1);
    memcpy(p, s, n + 1);
    return p;
}

char* amfuzz_gc_strndup(const char* s, size_t n) {
    size_t l = strnlen(s, n);
    char* p = (char*)amfuzz_gc_malloc(l + 1);
    memcpy(p, s, l);
    p[l] = 0;
    return p;
}

void amfuzz_gc_free(void* p) { (void)p; /* released with the arena */ }

void amfuzz_after_exec(void) {
    for (size_t i = 0; i < nblocks; i++) free(blocks[i]);
    nblocks = 0;
    if (capblocks > (1u << 20)) { free(blocks); blocks = NULL; capblocks = 0; }
}
