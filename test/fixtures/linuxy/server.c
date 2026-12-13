#include <stdio.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/prctl.h>
#include <linux/limits.h>
// #include <sys/inotify.h>   <- commented out, must not be reported
/* epoll_wait(  inside a block comment, must not be reported */
#ifdef __linux__
#include <sys/sysinfo.h>
#endif

int main(void) {
    int ep = epoll_create1(0);
    char buf[64];
    FILE *f = fopen("/proc/self/exe", "r");
    long n = syscall(SYS_gettid);
    void *p = mmap(0, 4096, 3, MAP_POPULATE, -1, 0);
    printf("epoll_wait( in a string is fine\n");
    return 0;
}
