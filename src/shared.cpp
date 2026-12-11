#include "shared.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
static HANDLE mutex, mapping;
#else
#include <fcntl.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <unistd.h>
static sem_t *sem;
static char shm_name[64];
#endif

static const uint32_t MAGIC = 0x4C414233;
static SharedData *data;

SharedData *shared_data() { return data; }

void shared_lock()
{
#ifdef _WIN32
    WaitForSingleObject(mutex, INFINITE);
#else
    while (sem_wait(sem) != 0 && errno == EINTR) {}
#endif
}

void shared_unlock()
{
#ifdef _WIN32
    ReleaseMutex(mutex);
#else
    sem_post(sem);
#endif
}

bool shared_open(const char *name)
{
#ifdef _WIN32
    char mutex_name[64], shm[64];
    snprintf(mutex_name, sizeof mutex_name, "Local\\%s_mutex", name);
    snprintf(shm, sizeof shm, "Local\\%s_shm", name);
    mutex = CreateMutexA(NULL, FALSE, mutex_name);
    if (!mutex) return false;
    shared_lock();
    mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SharedData), shm);
    if (mapping)
        data = (SharedData *)MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedData));
#else
    char sem_name[64];
    snprintf(sem_name, sizeof sem_name, "/%s_sem", name);
    snprintf(shm_name, sizeof shm_name, "/%s_shm", name);
    sem = sem_open(sem_name, O_CREAT, 0600, 1);
    if (sem == SEM_FAILED) return false;
    shared_lock();
    int fd = shm_open(shm_name, O_CREAT | O_RDWR, 0600);
    if (fd >= 0 && ftruncate(fd, sizeof(SharedData)) == 0) {
        void *p = mmap(NULL, sizeof(SharedData), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (p != MAP_FAILED) data = (SharedData *)p;
    }
    if (fd >= 0) close(fd);
#endif
    if (data) {
        if (data->magic != MAGIC) {
            memset(data, 0, sizeof *data);
            data->magic = MAGIC;
        }
        data->attached++;
    }
    shared_unlock();
    return data != NULL;
}

void shared_close()
{
    if (!data) return;
    shared_lock();
    data->attached--;
#ifndef _WIN32
    if (data->attached == 0) shm_unlink(shm_name);
#endif
    shared_unlock();
#ifdef _WIN32
    UnmapViewOfFile(data);
    CloseHandle(mapping);
    CloseHandle(mutex);
#else
    munmap(data, sizeof(SharedData));
    sem_close(sem);
#endif
    data = NULL;
}
