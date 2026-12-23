/* amfuzz — a small coverage-guided, in-process fuzzer for gcc builds.
 *
 * Why it exists: the build machines (and the GitHub Ubuntu runners we
 * use) ship gcc but not clang/libFuzzer. gcc can instrument code with
 * -fsanitize-coverage=trace-pc (and trace-cmp); this file provides the
 * callbacks, a mutation engine and a libFuzzer-like command line, so the
 * harnesses keep the standard libFuzzer entry points and also build
 * unchanged with `clang -fsanitize=fuzzer` where that is available.
 *
 * Target side (instrumented, with -fsanitize-coverage=trace-pc,trace-cmp):
 *   int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);
 *   int LLVMFuzzerInitialize(int* argc, char*** argv);        (optional)
 * This file must be compiled WITHOUT -fsanitize-coverage.
 *
 * Usage (same spelling as libFuzzer for the options it shares):
 *   fuzzer [options] CORPUS_DIR [SEED_DIR...]   fuzz; new inputs -> CORPUS_DIR
 *   fuzzer [options] FILE...                    run each file once (replay)
 *   fuzzer -minimize_crash=1 [options] FILE     shrink a crashing input
 * Options:
 *   -max_len=N          largest generated input (default 4096)
 *   -max_total_time=S   stop after S seconds (0 = no limit)
 *   -runs=N             stop after N executions
 *   -timeout=S          an input running longer than S s is a hang (default 10)
 *   -rss_limit_mb=N     RSS above N MiB is an out-of-memory (default 2048)
 *   -dict=FILE          AFL/libFuzzer dictionary (name="value" lines)
 *   -artifact_prefix=P  where crash-/timeout-/oom- files go (default ./)
 *   -seed=N             PRNG seed (default: time)
 *   -minimize_crash_time=S  time budget for -minimize_crash (default 120)
 * Exit status: 0 = no crash; a crash ends the process through the
 * sanitizer (exit 1) or through amfuzz (timeout 70, oom 71, minimize 0/1).
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <signal.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <dlfcn.h>
#include <link.h>

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size);
__attribute__((weak)) int LLVMFuzzerInitialize(int* argc, char*** argv);
/* Called after every execution when the harness defines it (e.g. to
 * release a per-execution allocation arena). */
__attribute__((weak)) void amfuzz_after_exec(void);
/* sanitizer_common hook: run our callback just before a report kills us. */
__attribute__((weak)) void __sanitizer_set_death_callback(void (*cb)(void));

/* ── coverage ──────────────────────────────────────────────────── */
#define MAP_BITS 16
#define MAP_SIZE (1u << MAP_BITS)
static uint8_t cov[MAP_SIZE] __attribute__((aligned(64)));
static uint8_t virgin[MAP_SIZE] __attribute__((aligned(64)));
static uintptr_t prev_loc;
static volatile int collecting;

void __sanitizer_cov_trace_pc(void) {
    uintptr_t pc = (uintptr_t)__builtin_return_address(0);
    uintptr_t h = (uintptr_t)((pc * 0x9E3779B97F4A7C15ull) >> (64 - MAP_BITS));
    cov[(h ^ prev_loc) & (MAP_SIZE - 1)]++;
    prev_loc = h >> 1;
}

/* trace-cmp: remember the constants the target compares against, so the
 * mutator can insert them (magic numbers, lengths, opcodes). */
#define MAGIC_MAX 512
static uint64_t magic[MAGIC_MAX];
static int magic_width[MAGIC_MAX];
static int magic_n;
static void add_magic(uint64_t v, int w) {
    if (!collecting) return;
    if (v < 2 || v == (uint64_t)-1) return;
    uint32_t slot = (uint32_t)((v * 0x9E3779B97F4A7C15ull) >> 55) & (MAGIC_MAX - 1);
    if (magic[slot] == v) return;
    if (magic[slot] == 0) magic_n++;
    magic[slot] = v; magic_width[slot] = w;
}
void __sanitizer_cov_trace_cmp1(uint8_t a, uint8_t b) { (void)a; (void)b; }
void __sanitizer_cov_trace_cmp2(uint16_t a, uint16_t b) { (void)a; (void)b; }
void __sanitizer_cov_trace_cmp4(uint32_t a, uint32_t b) { (void)a; (void)b; }
void __sanitizer_cov_trace_cmp8(uint64_t a, uint64_t b) { (void)a; (void)b; }
void __sanitizer_cov_trace_const_cmp1(uint8_t a, uint8_t b) { (void)a; (void)b; }
void __sanitizer_cov_trace_const_cmp2(uint16_t a, uint16_t b) { if (a != b) add_magic(a, 2); }
void __sanitizer_cov_trace_const_cmp4(uint32_t a, uint32_t b) { if (a != b) add_magic(a, 4); }
void __sanitizer_cov_trace_const_cmp8(uint64_t a, uint64_t b) { if (a != b) add_magic(a, 8); }
void __sanitizer_cov_trace_cmpf(float a, float b) { (void)a; (void)b; }
void __sanitizer_cov_trace_cmpd(double a, double b) { (void)a; (void)b; }
void __sanitizer_cov_trace_switch(uint64_t val, void* cases_) {
    const uint64_t* cases = (const uint64_t*)cases_;
    (void)val;
    uint64_t n = cases[0];
    for (uint64_t i = 0; i < n && i < 64; i++) add_magic(cases[2 + i], (int)(cases[1] / 8));
}

static inline uint8_t bucket(uint8_t c) {
    if (c == 0) return 0;
    if (c == 1) return 1;
    if (c == 2) return 2;
    if (c == 3) return 4;
    if (c < 8) return 8;
    if (c < 16) return 16;
    if (c < 32) return 32;
    if (c < 128) return 64;
    return 128;
}

/* Returns the number of new (edge, bucket) pairs; updates virgin. */
static int new_coverage(void) {
    int found = 0;
    const uint64_t* w = (const uint64_t*)cov;
    for (uint32_t k = 0; k < MAP_SIZE / 8; k++) {
        if (!w[k]) continue;
        for (uint32_t j = k * 8; j < k * 8 + 8; j++) {
            if (!cov[j]) continue;
            uint8_t b = bucket(cov[j]);
            if (b & ~virgin[j]) { virgin[j] |= b; found++; }
        }
    }
    return found;
}

static int coverage_edges(void) {
    int n = 0;
    for (uint32_t i = 0; i < MAP_SIZE; i++) if (virgin[i]) n++;
    return n;
}

/* ── PRNG ──────────────────────────────────────────────────────── */
static uint64_t rng_s;
static inline uint64_t rnd64(void) {
    uint64_t z = (rng_s += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
static inline size_t rnd(size_t n) { return n ? (size_t)(rnd64() % n) : 0; }

/* ── options / state ───────────────────────────────────────────── */
static size_t opt_max_len = 4096;
static long opt_max_total_time = 0;
static unsigned long long opt_runs = 0;
static int opt_timeout = 10;
static long opt_rss_limit_mb = 2048;
static const char* opt_artifact_prefix = "./";
static const char* opt_dict = NULL;
static int opt_minimize = 0;
static int opt_minimize_time = 120;
static uint64_t opt_seed = 0;

static const uint8_t* volatile cur_data;
static volatile size_t cur_size;
static volatile int in_exec;
static volatile int no_artifacts;
static struct timespec exec_start;
static unsigned long long total_execs;
static time_t t_begin;

static double now_s(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static uint64_t fnv64(const uint8_t* d, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) { h ^= d[i]; h *= 0x100000001b3ull; }
    return h;
}

static void write_file(const char* path, const uint8_t* d, size_t n) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    size_t off = 0;
    while (off < n) {
        ssize_t w = write(fd, d + off, n - off);
        if (w <= 0) break;
        off += (size_t)w;
    }
    close(fd);
}

static void save_artifact(const char* kind) {
    if (no_artifacts || !cur_data) return;
    char path[4096];
    snprintf(path, sizeof path, "%s%s-%016llx", opt_artifact_prefix, kind,
             (unsigned long long)fnv64((const uint8_t*)cur_data, cur_size));
    write_file(path, (const uint8_t*)cur_data, cur_size);
    fprintf(stderr, "==amfuzz== %s: input of %zu bytes saved to %s\n", kind, (size_t)cur_size, path);
}

static void print_stat_line(const char* tag) {
    fprintf(stderr, "amfuzz-stat %s execs=%llu time=%lds\n", tag, total_execs,
            (long)(time(NULL) - t_begin));
}

static void on_death(void) {
    if (in_exec) save_artifact("crash");
    print_stat_line("crash");
}

/* Harness-detected failure (an oracle mismatch): report and die like a
 * sanitizer would. */
void amfuzz_fail(const char* msg) {
    fprintf(stderr, "==amfuzz== ORACLE FAILURE: %s\n", msg);
    if (in_exec) save_artifact("crash");
    print_stat_line("crash");
    fflush(stderr);
    signal(SIGABRT, SIG_DFL);
    abort();
}

static void on_signal(int sig) {
    fprintf(stderr, "==amfuzz== deadly signal %d\n", sig);
    if (in_exec) save_artifact("crash");
    print_stat_line("crash");
    signal(sig, SIG_DFL);
    raise(sig);
}

static long rss_mb(void) {
    FILE* f = fopen("/proc/self/statm", "r");
    if (!f) return 0;
    long pages = 0, res = 0;
    if (fscanf(f, "%ld %ld", &pages, &res) != 2) res = 0;
    fclose(f);
    return res * (sysconf(_SC_PAGESIZE) / 1024) / 1024;
}

static void* watchdog(void* arg) {
    (void)arg;
    for (;;) {
        sleep(1);
        if (in_exec) {
            struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
            double el = (ts.tv_sec - exec_start.tv_sec) + (ts.tv_nsec - exec_start.tv_nsec) / 1e9;
            if (el > opt_timeout) {
                fprintf(stderr, "==amfuzz== TIMEOUT: an input ran for %.1f s\n", el);
                save_artifact("timeout");
                print_stat_line("timeout");
                _exit(70);
            }
        }
        if (opt_rss_limit_mb > 0) {
            long m = rss_mb();
            if (m > opt_rss_limit_mb) {
                fprintf(stderr, "==amfuzz== OUT OF MEMORY: rss %ld MiB > %ld MiB\n", m, opt_rss_limit_mb);
                save_artifact("oom");
                print_stat_line("oom");
                _exit(71);
            }
        }
    }
    return NULL;
}

/* ── one execution ─────────────────────────────────────────────── */
static void run_one(const uint8_t* d, size_t n) {
    /* A private, exactly-sized copy: ASan then catches a read one byte
     * past the end of the input, as libFuzzer does. */
    uint8_t* copy = (uint8_t*)malloc(n ? n : 1);
    if (n) memcpy(copy, d, n);
    memset(cov, 0, sizeof cov);
    prev_loc = 0;
    cur_data = copy; cur_size = n;
    clock_gettime(CLOCK_MONOTONIC, &exec_start);
    collecting = 1;
    in_exec = 1;
    LLVMFuzzerTestOneInput(copy, n);
    if (amfuzz_after_exec) amfuzz_after_exec();
    in_exec = 0;
    collecting = 0;
    cur_data = NULL;
    free(copy);
    total_execs++;
}

/* ── corpus ────────────────────────────────────────────────────── */
typedef struct { uint8_t* d; size_t n; } Unit;
static Unit* corpus; static size_t corpus_n, corpus_cap;
static const char* corpus_dir;

static void corpus_add(const uint8_t* d, size_t n, int save) {
    if (corpus_n == corpus_cap) {
        corpus_cap = corpus_cap ? corpus_cap * 2 : 256;
        corpus = (Unit*)realloc(corpus, corpus_cap * sizeof(Unit));
    }
    Unit u; u.n = n; u.d = (uint8_t*)malloc(n ? n : 1);
    if (n) memcpy(u.d, d, n);
    corpus[corpus_n++] = u;
    if (save && corpus_dir) {
        char path[4096];
        snprintf(path, sizeof path, "%s/%016llx", corpus_dir, (unsigned long long)fnv64(d, n));
        write_file(path, d, n);
    }
}

static uint8_t* read_file(const char* path, size_t* n_out) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); return NULL; }
    size_t n = (size_t)st.st_size;
    uint8_t* d = (uint8_t*)malloc(n ? n : 1);
    size_t off = 0;
    while (off < n) {
        ssize_t r = read(fd, d + off, n - off);
        if (r <= 0) break;
        off += (size_t)r;
    }
    close(fd);
    *n_out = off;
    return d;
}

static int is_dir(const char* p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static void load_dir(const char* dir) {
    DIR* dd = opendir(dir);
    if (!dd) return;
    struct dirent* e;
    char path[4096];
    while ((e = readdir(dd))) {
        if (e->d_name[0] == '.') continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        size_t n = 0;
        uint8_t* d = read_file(path, &n);
        if (!d) continue;
        if (n > opt_max_len) n = opt_max_len;
        run_one(d, n);
        if (new_coverage() > 0 || corpus_n == 0) corpus_add(d, n, 0);
        free(d);
    }
    closedir(dd);
}

/* ── dictionary ────────────────────────────────────────────────── */
typedef struct { uint8_t d[128]; size_t n; } Tok;
static Tok* dict; static size_t dict_n, dict_cap;

static void dict_add(const uint8_t* d, size_t n) {
    if (n == 0 || n > 128) return;
    if (dict_n == dict_cap) {
        dict_cap = dict_cap ? dict_cap * 2 : 64;
        dict = (Tok*)realloc(dict, dict_cap * sizeof(Tok));
    }
    memcpy(dict[dict_n].d, d, n); dict[dict_n].n = n; dict_n++;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void load_dict(const char* path) {
    FILE* f = fopen(path, "r");
    if (!f) { fprintf(stderr, "amfuzz: cannot open dictionary %s\n", path); exit(2); }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        char* q = strchr(line, '"');
        if (!q || line[0] == '#') continue;
        uint8_t tok[128]; size_t n = 0;
        for (char* p = q + 1; *p && *p != '"' && n < sizeof tok; p++) {
            if (*p == '\\' && p[1] == 'x' && hexval(p[2]) >= 0 && hexval(p[3]) >= 0) {
                tok[n++] = (uint8_t)(hexval(p[2]) * 16 + hexval(p[3])); p += 3;
            } else if (*p == '\\' && (p[1] == '\\' || p[1] == '"')) {
                tok[n++] = (uint8_t)p[1]; p++;
            } else {
                tok[n++] = (uint8_t)*p;
            }
        }
        dict_add(tok, n);
    }
    fclose(f);
}

/* ── mutations ─────────────────────────────────────────────────── */
static const char* ascii_numbers[] = {
    "0", "-0", "1", "-1", "127", "128", "255", "256", "65535", "65536",
    "2147483647", "2147483648", "-2147483649", "4294967296",
    "9223372036854775807", "9223372036854775808", "-9223372036854775808",
    "-9223372036854775809", "18446744073709551615", "18446744073709551616",
    "99999999999999999999999999", "1e308", "1e309", "-1e309", "1e-400",
    "0.0000001", "1E+2", "7fffffffffffffff", "ffffffffffffffff", "8000000000000000",
};
static const uint8_t interesting8[] = {0, 1, 0x7f, 0x80, 0xff, 0x7e, 0x7d, 0x40, 0x20, 0x0a, 0x0d, 0x09};

static size_t ins(uint8_t* d, size_t n, size_t maxn, size_t pos, const uint8_t* s, size_t sl) {
    if (n + sl > maxn) { if (n >= maxn) return n; sl = maxn - n; }
    if (pos > n) pos = n;
    memmove(d + pos + sl, d + pos, n - pos);
    memcpy(d + pos, s, sl);
    return n + sl;
}

static size_t mutate_once(uint8_t* d, size_t n, size_t maxn) {
    uint8_t tmp[64];
    switch (rnd(18)) {
    case 0: if (n) d[rnd(n)] ^= (uint8_t)(1u << rnd(8)); break;
    case 1: if (n) d[rnd(n)] = (uint8_t)rnd64(); break;
    case 2: if (n) d[rnd(n)] = interesting8[rnd(sizeof interesting8)]; break;
    case 3: if (n) d[rnd(n)] += (uint8_t)(rnd(17) - 8); break;
    case 4: { /* delete a range */
        if (n < 2) break;
        size_t len = 1 + rnd(rnd(4) ? (n < 16 ? n / 2 + 1 : 16) : n / 2 + 1);
        size_t pos = rnd(n - len + 1);
        memmove(d + pos, d + pos + len, n - pos - len);
        n -= len; break; }
    case 5: { /* insert random bytes */
        size_t len = 1 + rnd(8);
        for (size_t i = 0; i < len; i++) tmp[i] = (uint8_t)rnd64();
        n = ins(d, n, maxn, rnd(n + 1), tmp, len); break; }
    case 6: { /* overwrite with a copy of another range */
        if (n < 2) break;
        size_t len = 1 + rnd(n / 2);
        size_t from = rnd(n - len + 1), to = rnd(n - len + 1);
        memmove(d + to, d + from, len); break; }
    case 7: { /* duplicate a range in place */
        if (!n) break;
        size_t len = 1 + rnd(n < 64 ? n : 64);
        size_t from = rnd(n - len + 1);
        memcpy(tmp, d + from, len);
        n = ins(d, n, maxn, rnd(n + 1), tmp, len); break; }
    case 8: case 9: { /* dictionary token: insert / overwrite */
        if (!dict_n) break;
        Tok* t = &dict[rnd(dict_n)];
        if (rnd(2) || n < t->n) n = ins(d, n, maxn, rnd(n + 1), t->d, t->n);
        else memcpy(d + rnd(n - t->n + 1), t->d, t->n);
        break; }
    case 10: { /* a constant the target compared against */
        if (!magic_n) break;
        uint64_t v = 0; int w = 0;
        for (int tries = 0; tries < 8 && !v; tries++) { size_t s = rnd(MAGIC_MAX); v = magic[s]; w = magic_width[s]; }
        if (!v) break;
        if (w < 1 || w > 8) w = 8;
        int be = (int)rnd(2);
        for (int i = 0; i < w; i++) tmp[i] = (uint8_t)(v >> (8 * (be ? w - 1 - i : i)));
        if (rnd(2) || n < (size_t)w) n = ins(d, n, maxn, rnd(n + 1), tmp, (size_t)w);
        else memcpy(d + rnd(n - (size_t)w + 1), tmp, (size_t)w);
        break; }
    case 11: { /* splice with another corpus unit */
        if (corpus_n < 2) break;
        Unit* u = &corpus[rnd(corpus_n)];
        if (!u->n) break;
        size_t from = rnd(u->n), len = 1 + rnd(u->n - from);
        size_t pos = rnd(n + 1);
        if (rnd(2)) { n = pos; } /* cut here, then append */
        n = ins(d, n, maxn, pos, u->d + from, len);
        break; }
    case 12: { /* repeat a short chunk many times (nesting, long tokens) */
        if (!n) break;
        size_t len = 1 + rnd(n < 8 ? n : 8);
        size_t from = rnd(n - len + 1);
        memcpy(tmp, d + from, len);
        size_t times = (size_t)1 << rnd(rnd(4) ? 8 : 16);
        size_t pos = from;
        for (size_t i = 0; i < times && n + len <= maxn; i++) n = ins(d, n, maxn, pos, tmp, len);
        break; }
    case 13: { /* ASCII number */
        const char* s = ascii_numbers[rnd(sizeof ascii_numbers / sizeof *ascii_numbers)];
        n = ins(d, n, maxn, rnd(n + 1), (const uint8_t*)s, strlen(s)); break; }
    case 14: if (n >= 2) { size_t a = rnd(n), b = rnd(n); uint8_t t = d[a]; d[a] = d[b]; d[b] = t; } break;
    case 15: if (n) { size_t a = rnd(n); if (d[a] >= 'a' && d[a] <= 'z') d[a] -= 32; else if (d[a] >= 'A' && d[a] <= 'Z') d[a] += 32; } break;
    case 16: if (n) n = rnd(n + 1); break;
    case 17: { /* 16/32-bit arithmetic on a big-endian field (lengths) */
        if (n < 2) break;
        size_t p = rnd(n - 1);
        uint16_t v = (uint16_t)((d[p] << 8) | d[p + 1]);
        v = (uint16_t)(v + (int)rnd(65) - 32);
        d[p] = (uint8_t)(v >> 8); d[p + 1] = (uint8_t)v; break; }
    }
    return n;
}

static size_t mutate(uint8_t* d, size_t n, size_t maxn) {
    size_t k = (size_t)1 << rnd(4);
    for (size_t i = 0; i < k; i++) n = mutate_once(d, n, maxn);
    return n;
}

/* ── modes ─────────────────────────────────────────────────────── */
static int replay(int nfiles, char** files) {
    for (int i = 0; i < nfiles; i++) {
        size_t n = 0;
        uint8_t* d = read_file(files[i], &n);
        if (!d) { fprintf(stderr, "amfuzz: cannot read %s\n", files[i]); return 2; }
        fprintf(stderr, "Running: %s (%zu bytes)\n", files[i], n);
        run_one(d, n);
        fprintf(stderr, "Executed %s\n", files[i]);
        free(d);
    }
    fprintf(stderr, "amfuzz: replayed %d input(s), no crash\n", nfiles);
    return 0;
}

/* Child-process check used by the minimizer: does `d` still crash? */
static int crashes(const uint8_t* d, size_t n) {
    pid_t pid = fork();
    if (pid == 0) {
        int nul = open("/dev/null", O_WRONLY);
        if (nul >= 0) { dup2(nul, 2); dup2(nul, 1); }
        no_artifacts = 1;
        alarm((unsigned)opt_timeout);
        run_one(d, n);
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return !(WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

static int minimize(const char* path) {
    size_t n = 0;
    uint8_t* d = read_file(path, &n);
    if (!d) { fprintf(stderr, "amfuzz: cannot read %s\n", path); return 2; }
    if (!crashes(d, n)) { fprintf(stderr, "amfuzz: %s does not crash\n", path); return 1; }
    double deadline = now_s() + opt_minimize_time;
    uint8_t* c = (uint8_t*)malloc(n ? n : 1);
    size_t chunk = n / 2 ? n / 2 : 1;
    while (chunk >= 1 && now_s() < deadline) {
        int progress = 0;
        for (size_t pos = 0; pos + chunk <= n && now_s() < deadline; ) {
            memcpy(c, d, pos);
            memcpy(c + pos, d + pos + chunk, n - pos - chunk);
            if (crashes(c, n - chunk)) {
                memcpy(d, c, n - chunk); n -= chunk; progress = 1;
            } else {
                pos += chunk;
            }
        }
        if (!progress) { if (chunk == 1) break; chunk /= 2; }
    }
    char out[4096];
    snprintf(out, sizeof out, "%sminimized-%016llx", opt_artifact_prefix,
             (unsigned long long)fnv64(d, n));
    write_file(out, d, n);
    fprintf(stderr, "amfuzz: minimized to %zu bytes: %s\n", n, out);
    return 0;
}

static int fuzz(int ndirs, char** dirs) {
    corpus_dir = dirs[0];
    mkdir(corpus_dir, 0755);
    for (int i = 0; i < ndirs; i++) load_dir(dirs[i]);
    if (corpus_n == 0) { uint8_t z = 0; corpus_add(&z, 0, 0); }
    fprintf(stderr, "amfuzz: loaded %zu corpus unit(s), %d edges, %zu dict tokens, max_len %zu\n",
            corpus_n, coverage_edges(), dict_n, opt_max_len);
    uint8_t* buf = (uint8_t*)malloc(opt_max_len + 1);
    double t0 = now_s(), last = t0;
    unsigned long long last_execs = total_execs;
    for (;;) {
        Unit* u;
        if (corpus_n > 10 && rnd(5) == 0) u = &corpus[corpus_n - 1 - rnd(corpus_n / 10)];
        else u = &corpus[rnd(corpus_n)];
        size_t n = u->n > opt_max_len ? opt_max_len : u->n;
        memcpy(buf, u->d, n);
        n = mutate(buf, n, opt_max_len);
        run_one(buf, n);
        if (new_coverage() > 0) corpus_add(buf, n, 1);
        if ((total_execs & 15) == 0) {
            double t = now_s();
            if (t - last >= 30) {
                fprintf(stderr, "#%llu\tcov: %d corp: %zu exec/s: %.0f magic: %d rss: %ldMb\n",
                        total_execs, coverage_edges(), corpus_n,
                        (total_execs - last_execs) / (t - last), magic_n, rss_mb());
                last = t; last_execs = total_execs;
            }
            if (opt_max_total_time && t - t0 >= opt_max_total_time) break;
        }
        if (opt_runs && total_execs >= opt_runs) break;
    }
    fprintf(stderr, "#DONE\tcov: %d corp: %zu\n", coverage_edges(), corpus_n);
    print_stat_line("done");
    return 0;
}

static int parse_opt(const char* a) {
    if (a[0] != '-') return 0;
    const char* eq = strchr(a, '=');
    if (!eq) return 0;
    size_t kl = (size_t)(eq - a - 1);
    const char* v = eq + 1;
#define K(s) (kl == strlen(s) && strncmp(a + 1, s, kl) == 0)
    if (K("max_len")) opt_max_len = strtoull(v, NULL, 10);
    else if (K("max_total_time")) opt_max_total_time = atol(v);
    else if (K("runs")) opt_runs = strtoull(v, NULL, 10);
    else if (K("timeout")) opt_timeout = atoi(v);
    else if (K("rss_limit_mb")) opt_rss_limit_mb = atol(v);
    else if (K("dict")) opt_dict = v;
    else if (K("artifact_prefix")) opt_artifact_prefix = v;
    else if (K("seed")) opt_seed = strtoull(v, NULL, 10);
    else if (K("minimize_crash")) opt_minimize = atoi(v);
    else if (K("minimize_crash_time")) opt_minimize_time = atoi(v);
    else fprintf(stderr, "amfuzz: ignoring unknown option %s\n", a);
#undef K
    return 1;
}

const char* __asan_default_options(void) {
    return "detect_leaks=0:handle_abort=1:handle_sigill=1:allocator_may_return_null=0:"
           "max_allocation_size_mb=2048:detect_stack_use_after_return=0";
}
const char* __ubsan_default_options(void) {
    return "halt_on_error=1:print_stacktrace=1";
}

/* gcc links ASan and UBSan as two runtimes, each with its own copy of
 * sanitizer_common and so its own death callback: register ours with
 * every loaded sanitizer runtime, not only the one the linker bound. */
static int register_death_cb(struct dl_phdr_info* info, size_t sz, void* arg) {
    (void)sz; (void)arg;
    const char* name = info->dlpi_name;
    if (!name || !strstr(name, "san")) return 0;
    void* h = dlopen(name, RTLD_LAZY | RTLD_NOLOAD);
    if (!h) return 0;
    void (*set)(void (*)(void)) = (void (*)(void (*)(void)))dlsym(h, "__sanitizer_set_death_callback");
    if (set) set(on_death);
    return 0;
}

int main(int argc, char** argv) {
    if (LLVMFuzzerInitialize) LLVMFuzzerInitialize(&argc, &argv);
    char** pos = (char**)calloc((size_t)argc + 1, sizeof(char*));
    int npos = 0;
    for (int i = 1; i < argc; i++) if (!parse_opt(argv[i])) pos[npos++] = argv[i];
    rng_s = opt_seed ? opt_seed : ((uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32));
    t_begin = time(NULL);
    if (opt_dict) load_dict(opt_dict);
    if (__sanitizer_set_death_callback) __sanitizer_set_death_callback(on_death);
    dl_iterate_phdr(register_death_cb, NULL);
    if (!opt_minimize) {
        /* Without a sanitizer runtime handling them, report these ourselves. */
        if (!__sanitizer_set_death_callback) {
            signal(SIGSEGV, on_signal); signal(SIGBUS, on_signal);
            signal(SIGABRT, on_signal); signal(SIGFPE, on_signal); signal(SIGILL, on_signal);
        }
        pthread_t th; pthread_create(&th, NULL, watchdog, NULL); pthread_detach(th);
    }
    if (npos == 0) {
        fprintf(stderr, "usage: %s [-options] CORPUS_DIR [SEED_DIR...] | FILE...\n", argv[0]);
        return 2;
    }
    if (opt_minimize) return minimize(pos[0]);
    if (is_dir(pos[0])) return fuzz(npos, pos);
    return replay(npos, pos);
}
