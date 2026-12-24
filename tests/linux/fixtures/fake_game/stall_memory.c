/* Memory stalls: large allocation and page faults (anonymous or file backed). */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "game.h"

int stall_alloc(long megabytes)
{
    size_t size = (size_t)megabytes << 20;
    void *mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (mem == MAP_FAILED)
        return -1;
    memset(mem, 0x5a, size);
    return munmap(mem, size);
}

int prepare_fault_file(const char *dir, long megabytes)
{
    void *chunk = malloc(1 << 20);
    int fd = chunk ? scratch_file(dir) : -1;

    if (fd >= 0 && write_megabytes(fd, megabytes, chunk)) {
        close(fd);
        fd = -1;
    }
    free(chunk);
    return fd;
}

/* One access per 4 KiB page; huge pages and readahead are disabled. */
int stall_pagefault(const struct stall *stall)
{
    size_t size = (size_t)stall->value << 20;
    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    int flags = stall->major ? MAP_PRIVATE : MAP_PRIVATE | MAP_ANONYMOUS;
    volatile unsigned char *mem;
    unsigned char sum = 0;

    if (stall->major)
        posix_fadvise(stall->fd, 0, 0, POSIX_FADV_DONTNEED);
    mem = mmap(NULL, size, PROT_READ | PROT_WRITE, flags, stall->major ? stall->fd : -1, 0);
    if (mem == MAP_FAILED)
        return -1;
    madvise((void *)mem, size, stall->major ? MADV_RANDOM : MADV_NOHUGEPAGE);
    for (size_t offset = 0; offset < size; offset += page) {
        if (stall->major)
            sum ^= mem[offset];
        else
            mem[offset] = 1;
    }
    (void)sum;
    return munmap((void *)mem, size);
}
