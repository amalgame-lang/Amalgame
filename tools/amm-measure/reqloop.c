// reqloop.c — sends HTTP/1.1 requests strictly one at a time on ONE keep-alive
// connection and reads each response fully (Content-Length) before sending the
// next. Gives allocsurv.so clean request boundaries.
//   reqloop PORT COUNT read            GET /bench/note/<random 1..10000>
//   reqloop PORT COUNT write COOKIE    POST /api/notes {"body":...} with the cookie
// Build: gcc -O2 -o reqloop reqloop.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <strings.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

static int wall(int fd, const char* b, size_t n) {
    while (n) { ssize_t w = write(fd, b, n); if (w <= 0) return -1; b += w; n -= (size_t) w; }
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: reqloop PORT COUNT read|write [COOKIE]\n"); return 2; }
    int port = atoi(argv[1]); long count = atol(argv[2]); int wr = !strcmp(argv[3], "write");
    const char* cookie = argc > 4 ? argv[4] : "";
    int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t) port) };
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr*) &a, sizeof a)) { perror("connect"); return 1; }
    srand(42);
    static char req[4096], buf[1 << 20];
    long st[6] = {0};
    for (long i = 0; i < count; i++) {
        int n;
        if (wr) {
            const char* body = "{\"body\":\"written by the benchmark\"}";
            n = snprintf(req, sizeof req, "POST /api/notes HTTP/1.1\r\nHost: localhost\r\nContent-Type: application/json\r\n"
                         "Cookie: %s\r\nContent-Length: %zu\r\n\r\n%s", cookie, strlen(body), body);
        } else {
            n = snprintf(req, sizeof req, "GET /bench/note/%d HTTP/1.1\r\nHost: localhost\r\n\r\n", 1 + rand() % 10000);
        }
        if (wall(fd, req, (size_t) n)) { fprintf(stderr, "write failed at %ld\n", i); return 1; }
        size_t got = 0; char* eoh = NULL;
        while (!eoh) {
            ssize_t r = read(fd, buf + got, sizeof buf - 1 - got);
            if (r <= 0) { fprintf(stderr, "closed at %ld\n", i); return 1; }
            got += (size_t) r; buf[got] = 0; eoh = strstr(buf, "\r\n\r\n");
        }
        int code = atoi(buf + 9);
        long cl = 0;
        for (char* p = buf; p < eoh; p++)
            if ((p == buf || p[-1] == '\n') && !strncasecmp(p, "content-length:", 15)) cl = atol(p + 15);
        size_t need = (size_t) (eoh + 4 - buf) + (size_t) cl;
        while (got < need) {
            ssize_t r = read(fd, buf + got, sizeof buf - 1 - got);
            if (r <= 0) { fprintf(stderr, "closed in body at %ld\n", i); return 1; }
            got += (size_t) r;
        }
        if (got != need) { fprintf(stderr, "extra bytes at %ld\n", i); return 1; }
        st[code / 100 < 6 ? code / 100 : 0]++;
    }
    printf("requests %ld 2xx %ld 3xx %ld 4xx %ld 5xx %ld other %ld\n", count, st[2], st[3], st[4], st[5], st[0] + st[1]);
    close(fd);
    return 0;
}
