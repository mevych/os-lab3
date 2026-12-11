#include "platform.h"

#include <cstdio>
#include <ctime>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

void time_str(char *buf, size_t size)
{
#ifdef _WIN32
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(buf, size, "%04u-%02u-%02u %02u:%02u:%02u.%03u", t.wYear, t.wMonth,
             t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
#else
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    tm lt;
    localtime_r(&ts.tv_sec, &lt);
    char date[32];
    strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", &lt);
    snprintf(buf, size, "%s.%03ld", date, ts.tv_nsec / 1000000);
#endif
}

int64_t mono_ms()
{
#ifdef _WIN32
    return (int64_t)GetTickCount64();
#else
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

void sleep_ms(int64_t ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    timespec ts = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

long my_pid()
{
#ifdef _WIN32
    return (long)GetCurrentProcessId();
#else
    return (long)getpid();
#endif
}

std::string self_path()
{
    char buf[4096];
#ifdef _WIN32
    long n = (long)GetModuleFileNameA(NULL, buf, sizeof buf);
#else
    long n = (long)readlink("/proc/self/exe", buf, sizeof buf - 1);
#endif
    return std::string(buf, n > 0 ? (size_t)n : 0);
}
