// sensor-hub, QNX-native: one thread, one channel, every event a pulse.
//   - the 1 Hz sample tick is a kernel timer that delivers a pulse (timer_create + SIGEV_PULSE)
//   - "a client is waiting" is a pulse from io-sock, armed with ionotify()
// No poll() loop, no timeouts to compute: the thread blocks in MsgReceivePulse() until the kernel or io-sock wakes it.
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <process.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/slog2.h>
#include <sys/socket.h>

enum { PULSE_TICK = _PULSE_CODE_MINAVAIL, PULSE_CLIENT };

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static double read_sensor(unsigned long n) { return 21.5 + (double)(n % 20) * 0.1; }

static void die(const char *what) { perror(what); exit(1); }

int main(int argc, char **argv) {
    const int port = argc > 1 ? atoi(argv[1]) : 8080;

    // Log to slogger2 as well as stdout: `slog2info -b sensor_hub` on the target shows it.
    slog2_buffer_set_config_t cfg = {.num_buffers = 1, .buffer_set_name = "sensor_hub", .verbosity_level = SLOG2_INFO};
    cfg.buffer_config[0].buffer_name = "main";
    cfg.buffer_config[0].num_pages = 4;
    slog2_buffer_t slog;
    const int have_slog = slog2_register(&cfg, &slog, 0) == 0;

    // A channel to receive pulses on, and a side-channel connection to it for the events to target.
    const int chid = ChannelCreate(_NTO_CHF_PRIVATE);
    if (chid < 0) die("ChannelCreate");
    const int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid < 0) die("ConnectAttach");

    // 1 Hz sampling: a kernel timer that delivers a pulse.
    struct sigevent tick;
    SIGEV_PULSE_INIT(&tick, coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_TICK, 0);
    timer_t timer;
    if (timer_create(CLOCK_MONOTONIC, &tick, &timer) < 0) die("timer_create");
    struct itimerspec every_second = {{1, 0}, {1, 0}};
    timer_settime(timer, 0, &every_second, NULL);

    // The listening socket, non-blocking so we can drain accept() after each notification.
    const int lsock = socket(AF_INET, SOCK_STREAM, 0);
    if (lsock < 0) die("socket");
    int one = 1;
    setsockopt(lsock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(lsock, (struct sockaddr *)&a, sizeof a) < 0 || listen(lsock, 16) < 0) die("bind/listen");
    fcntl(lsock, F_SETFL, fcntl(lsock, F_GETFL) | O_NONBLOCK);

    // "Client waiting" pulse from io-sock. QNX 8 servers only deliver events the client has registered for that server.
    struct sigevent client;
    SIGEV_PULSE_INIT(&client, coid, SIGEV_PULSE_PRIO_INHERIT, PULSE_CLIENT, 0);
    if (MsgRegisterEvent(&client, lsock) < 0) die("MsgRegisterEvent");

    printf("sensor_hub (QNX-native, pid %d): channel %d, serving on :%d\n", getpid(), chid, port);
    fflush(stdout);
    if (have_slog) slog2f(slog, 0, SLOG2_INFO, "serving on :%d", port);

    const double start = now_seconds();
    unsigned long samples = 0, served = 0;
    double reading = read_sensor(0);
    for (int armed = 0;;) {
        if (!armed) {
            // Arm the notification. If a client is already waiting, ionotify says so instead of sending a pulse.
            const int ready = ionotify(lsock, _NOTIFY_ACTION_POLLARM, _NOTIFY_COND_INPUT, &client);
            if (ready < 0) die("ionotify");
            armed = 1;
            if (!(ready & _NOTIFY_COND_INPUT)) goto wait;
        } else {
        wait:;
            struct _pulse p;
            if (MsgReceivePulse(chid, &p, sizeof p, NULL) < 0) {
                if (errno == EINTR) continue;
                die("MsgReceivePulse");
            }
            if (p.code == PULSE_TICK) {
                samples++;
                reading = read_sensor(samples);
                continue;
            }
            if (p.code != PULSE_CLIENT) continue;
        }
        // Serve everyone who is waiting, then re-arm.
        for (int c; (c = accept(lsock, NULL, NULL)) >= 0;) {
            char req[1024];
            (void)read(c, req, sizeof req);
            char body[160];
            int len = snprintf(body, sizeof body, "uptime=%.1fs samples=%lu temperature=%.1fC served=%lu (QNX pulses)\n",
                               now_seconds() - start, samples, reading, ++served);
            dprintf(c, "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\nContent-Length: %d\r\n\r\n%s", len, body);
            close(c);
            if (have_slog) slog2f(slog, 0, SLOG2_INFO, "served client %lu", served);
        }
        armed = 0;
    }
}
