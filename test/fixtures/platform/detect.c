#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <sys/epoll.h>
#else
#error "Unsupported platform"
#endif

#if __has_include(<sys/epoll.h>)
#include <sys/epoll.h>
#endif

#ifndef __linux__
static int a(void) { return epoll_wait(0, 0, 0, 0); }
#else
static int b(void) { return epoll_wait(0, 0, 0, 0); }
#endif

#ifdef MAP_POPULATE
static int flags = MAP_POPULATE;
#endif

#if defined(__unix__) && !defined(__APPLE__)
static const char *meminfo = R"(/proc/meminfo)";
#endif

#if SOME_UNKNOWN_FEATURE
static int c(void) { return eventfd(0, 0); }
#endif

struct S { int (*clone)(void); } s;
static int d(void) { return s.clone() + clone(0, 0, 0, 0); }

#define WAIT(fd) epoll_wait(fd, 0, 0, 0)
