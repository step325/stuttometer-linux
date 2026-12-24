/* Processes that rename themselves in a loop, as any unprivileged program may do.
 * usage: rename_storm PROCESSES NAME */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int count = argc == 3 ? atoi(argv[1]) : 0;

    if (count < 1 || count > 64) {
        fprintf(stderr, "usage: rename_storm PROCESSES NAME\n");
        return 2;
    }
    for (int i = 0; i < count; i++) {
        if (fork())
            continue;
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        for (;;)
            prctl(PR_SET_NAME, argv[2]);
    }
    puts("ready");
    fflush(stdout);
    pause();
    return 0;
}
