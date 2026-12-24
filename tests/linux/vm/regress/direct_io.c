#include "direct_io.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <linux/aio_abi.h>

#include "bpf_fixture.h"

enum { WRITERS = 8, BATCH = 128, BLOCK = 4096, AREAS = 64 };

static void shuffle(int *order)
{
    for (int i = 0; i < BATCH; i++)
        order[i] = i;
    for (int i = BATCH - 1; i > 0; i--) {
        int other = rand() % (i + 1), swapped = order[i];

        order[i] = order[other];
        order[other] = swapped;
    }
}

static int write_batch(aio_context_t context, int fd, void *data, long first_block)
{
    struct iocb blocks[BATCH] = { 0 }, *list[BATCH];
    struct io_event events[BATCH];
    int order[BATCH];

    shuffle(order);
    for (int i = 0; i < BATCH; i++) {
        blocks[i].aio_fildes = (__u32)fd;
        blocks[i].aio_lio_opcode = IOCB_CMD_PWRITE;
        blocks[i].aio_buf = (__u64)(unsigned long)data;
        blocks[i].aio_nbytes = BLOCK;
        blocks[i].aio_offset = (first_block + order[i]) * BLOCK;
        list[i] = &blocks[i];
    }
    for (long sent = 0; sent < BATCH;) {
        long accepted = syscall(SYS_io_submit, context, BATCH - sent, list + sent);

        if (accepted <= 0)
            return -1;
        sent += accepted;
    }
    return syscall(SYS_io_getevents, context, BATCH, BATCH, events, NULL) == BATCH ? 0 : -1;
}

static int run_writer(const char *device, int writer, int rounds)
{
    aio_context_t context = 0;
    void *data = NULL;
    int fd = open(device, O_WRONLY | O_DIRECT);

    if (fd < 0 || posix_memalign(&data, BLOCK, BLOCK) || syscall(SYS_io_setup, BATCH, &context))
        return 1;
    memset(data, writer, BLOCK);
    srand((unsigned int)writer + 1);
    for (int round = 0; round < rounds; round++)
        if (write_batch(context, fd, data, ((long)(rand() % AREAS) * WRITERS + writer) * BATCH))
            return 1;
    return 0;
}

void write_shuffled(const char *device, int rounds)
{
    int status, failed = 0;

    for (int writer = 0; writer < WRITERS; writer++) {
        pid_t pid = fork();

        if (pid < 0)
            die("fork");
        if (pid == 0)
            _exit(run_writer(device, writer, rounds));
    }
    for (int writer = 0; writer < WRITERS; writer++)
        failed |= wait(&status) < 0 || status != 0;
    if (failed)
        die("a disk writer failed");
}
