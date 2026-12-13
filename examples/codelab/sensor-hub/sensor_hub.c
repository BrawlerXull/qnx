// sensor-hub: samples a sensor once a second and serves the latest reading over HTTP.
// Written for Linux. The qnxport codelab (docs/CODELAB.md) ports it to QNX 8.0.
#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/timerfd.h>

static double uptime_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_BOOTTIME, &ts);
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
    if (readlink("/proc/self/exe", exe, sizeof exe - 1) < 0) strcpy(exe, argv[0]);
    struct sysinfo si;
    sysinfo(&si);
    printf("%s (tid %ld): %d CPUs, %lu MiB RAM, serving on :%d\n", exe, (long)syscall(SYS_gettid), get_nprocs(),
           (unsigned long)(si.totalram * si.mem_unit >> 20), port);
    fflush(stdout);

    const int lsock = listen_on(port);
    const int tfd = timerfd_create(CLOCK_MONOTONIC, 0);
    struct itimerspec every_second = {{1, 0}, {1, 0}};
    timerfd_settime(tfd, 0, &every_second, NULL);

    const int ep = epoll_create1(0);
    struct epoll_event ev = {.events = EPOLLIN};
    ev.data.fd = lsock;
    epoll_ctl(ep, EPOLL_CTL_ADD, lsock, &ev);
    ev.data.fd = tfd;
    epoll_ctl(ep, EPOLL_CTL_ADD, tfd, &ev);

    unsigned long samples = 0;
    double reading = read_sensor(0);
    for (;;) {
        struct epoll_event ready[8];
        int n = epoll_wait(ep, ready, 8, -1);
        if (n < 0 && errno == EINTR) continue;
        for (int i = 0; i < n; i++) {
            if (ready[i].data.fd == tfd) {
                uint64_t expirations;
                if (read(tfd, &expirations, sizeof expirations) == sizeof expirations) samples += expirations;
                reading = read_sensor(samples);
            } else {
                int c = accept(lsock, NULL, NULL);
                if (c < 0) continue;
                char req[1024];
                (void)read(c, req, sizeof req);
                char body[128];
                int len = snprintf(body, sizeof body, "uptime=%.1fs samples=%lu temperature=%.1fC\n", uptime_seconds(), samples, reading);
                dprintf(c, "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %d\r\n\r\n%s", len, body);
                close(c);
            }
        }
    }
}
