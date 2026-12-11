#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include "platform.h"
#include "proclaunch.h"
#include "shared.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <pthread.h>
#endif

static FILE *logfile;
static std::atomic<bool> stop{false};
static std::string self;
static pl_process child[2];
static int running[2];

static void log_line(const char *fmt, ...)
{
    char t[40];
    time_str(t, sizeof t);
    fprintf(logfile, "%s [%ld] ", t, my_pid());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(logfile, fmt, ap);
    va_end(ap);
    fputc('\n', logfile);
    fflush(logfile);
}

static void run_copy(int n)
{
#ifdef _WIN32
    SetConsoleCtrlHandler(NULL, TRUE);
#else
    signal(SIGINT, SIG_IGN);
#endif
    SharedData *d = shared_data();
    shared_lock();
    log_line("start (copy %d)", n);
    d->counter = (n == 1) ? d->counter + 10 : d->counter * 2;
    shared_unlock();
    if (n == 2) {
        sleep_ms(2000);
        shared_lock();
        d->counter /= 2;
        shared_unlock();
    }
    shared_lock();
    log_line("exit (copy %d)", n);
    shared_unlock();
}

static void reap()
{
    int code;
    for (int i = 0; i < 2; i++)
        if (running[i] && pl_poll(&child[i], &code) != 0) running[i] = 0;
}

static void tick()
{
    long me = my_pid();
    shared_lock();
    SharedData *d = shared_data();
    d->counter += 1;
    int64_t now = mono_ms();
    if (d->leader_pid == me) {
        d->leader_beat = now;
    } else if (d->leader_pid == 0 || now - d->leader_beat > 1000) {
        d->leader_pid = me;
        d->leader_beat = now;
        log_line("became the leader");
    }
    shared_unlock();
    reap();
}

static void log_counter()
{
    shared_lock();
    SharedData *d = shared_data();
    if (d->leader_pid == my_pid()) log_line("counter = %lld", (long long)d->counter);
    shared_unlock();
}

static bool is_leader()
{
    shared_lock();
    bool r = shared_data()->leader_pid == my_pid();
    shared_unlock();
    return r;
}

static void start_copies()
{
    reap();
    for (int i = 0; i < 2; i++) {
        if (running[i]) {
            shared_lock();
            log_line("copy %d (pid %ld) is still running, not started", i + 1, child[i].pid);
            shared_unlock();
            continue;
        }
        const char *args[] = { self.c_str(), i == 0 ? "--copy1" : "--copy2", NULL };
        running[i] = (pl_start(args, &child[i]) == 0);
    }
}

static void timer_thread()
{
    const int period[3] = { 300, 1000, 3000 };
    int64_t next[3], t0 = mono_ms();
    for (int i = 0; i < 3; i++) next[i] = t0 + period[i];
    while (!stop) {
        int64_t now = mono_ms();
        int64_t wake = std::min({ next[0], next[1], next[2] });
        if (wake > now) {
            sleep_ms(wake - now);
            continue;
        }
        for (int i = 0; i < 3; i++) {
            if (next[i] > now) continue;
            next[i] += period[i];
            if (i == 0) tick();
            else if (i == 1) log_counter();
            else if (is_leader()) start_copies();
        }
    }
}

#ifdef _WIN32
static BOOL WINAPI on_ctrl(DWORD)
{
    stop = true;
    CloseHandle(GetStdHandle(STD_INPUT_HANDLE));
    Sleep(5000);
    return TRUE;
}
#else
static void on_sigint(int) { stop = true; }
#endif

int main(int argc, char **argv)
{
    int copy = 0;
    if (argc > 1) copy = !strcmp(argv[1], "--copy1") ? 1 : !strcmp(argv[1], "--copy2") ? 2 : 0;

    logfile = fopen("lab3.log", "a");
    if (!logfile || !shared_open("lab3")) {
        fprintf(stderr, "cannot open log file or shared memory\n");
        return 1;
    }
    if (copy) {
        run_copy(copy);
        shared_close();
        return 0;
    }

    self = self_path();
    shared_lock();
    log_line("start");
    shared_unlock();
    printf("Type a number to set the counter, q to quit (Ctrl+C also works)\n");

#ifdef _WIN32
    SetConsoleCtrlHandler(on_ctrl, TRUE);
    std::thread timer(timer_thread);
#else
    struct sigaction sa = {};
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
    sigset_t set, old;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    pthread_sigmask(SIG_BLOCK, &set, &old);
    std::thread timer(timer_thread);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
#endif

    char line[64];
    while (!stop && fgets(line, sizeof line, stdin)) {
        if (line[0] == 'q') break;
        char *end;
        long long v = strtoll(line, &end, 10);
        if (end != line) {
            shared_lock();
            shared_data()->counter = v;
            shared_unlock();
        }
    }

    stop = true;
    timer.join();
    shared_lock();
    if (shared_data()->leader_pid == my_pid()) shared_data()->leader_pid = 0;
    shared_unlock();
    for (int i = 0; i < 2; i++) {
        int code;
        if (running[i]) pl_wait(&child[i], &code);
    }
    shared_lock();
    log_line("exit");
    shared_unlock();
    shared_close();
    fclose(logfile);
    return 0;
}
