// sensor-hub: samples a sensor once a second and serves the latest reading over HTTP.
// Ported to QNX 8.0 in the qnxport codelab (docs/CODELAB.md); still builds and runs on Linux.
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#ifdef __QNX__
#include <process.h>     /* gettid(), _cmdname() */
#include <sys/syspage.h> /* SYSPAGE_ENTRY() */
#endif

/* Total RAM in bytes. On QNX sysconf(_SC_PHYS_PAGES) returns -1: the system page lists the RAM instead. */
static unsigned long long total_ram(void) {
#ifdef __QNX__
    const struct asinfo_entry *as = SYSPAGE_ENTRY(asinfo);
    const size_t n = _syspage_ptr->asinfo.entry_size / sizeof *as;
    const char *names = SYSPAGE_ENTRY(strings)->data;
    unsigned long long total = 0;
    for (size_t i = 0; i < n; i++)
        if (strcmp(names + as[i].name, "ram") == 0) total += as[i].end - as[i].start + 1;
    return total;
#else
    return (unsigned long long)sysconf(_SC_PHYS_PAGES) * (unsigned long long)sysconf(_SC_PAGESIZE);
#endif
}

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* A stand-in for real hardware: a temperature that drifts with the sample count. */
static double read_sensor(unsigned long n) { return 21.5 + (double)(n % 20) * 0.1; }

static int listen_on(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); exit(1); }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 16) < 0) { perror("bind/listen"); exit(1); }
    return s;
}

int main(int argc, char **argv) {
    const int port = argc > 1 ? atoi(argv[1]) : 8080;

    char exe[256] = {0};
#ifdef __QNX__
    if (_cmdname(exe) == NULL) strcpy(exe, argv[0]);
#else
    if (readlink("/proc/self/exe", exe, sizeof exe - 1) < 0) strcpy(exe, argv[0]);
#endif
    const long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    const unsigned long ram_mib = (unsigned long)(total_ram() >> 20);
    printf("%s (tid %ld): %ld CPUs, %lu MiB RAM, serving on :%d\n", exe, (long)gettid(), cpus, ram_mib, port);
    fflush(stdout);

    const int lsock = listen_on(port);
    const double start = now_seconds();
    double next_sample = start + 1.0;
    unsigned long samples = 0;
    double reading = read_sensor(0);

    for (;;) {
        /* One poll() replaces epoll + timerfd: wait for a client, or until the next sample is due. */
        int timeout_ms = (int)((next_sample - now_seconds()) * 1000.0);
        if (timeout_ms < 0) timeout_ms = 0;
        struct pollfd pfd = {.fd = lsock, .events = POLLIN};
        int n = poll(&pfd, 1, timeout_ms);
        if (n < 0 && errno != EINTR) { perror("poll"); return 1; }

        while (now_seconds() >= next_sample) {
            samples++;
            reading = read_sensor(samples);
            next_sample += 1.0;
        }
        if (n > 0 && (pfd.revents & POLLIN)) {
            int c = accept(lsock, NULL, NULL);
            if (c < 0) continue;
            char req[1024];
            (void)read(c, req, sizeof req);
            char body[128];
            int len = snprintf(body, sizeof body, "uptime=%.1fs samples=%lu temperature=%.1fC\n", now_seconds() - start, samples, reading);
            dprintf(c, "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %d\r\n\r\n%s", len, body);
            close(c);
        }
    }
}
