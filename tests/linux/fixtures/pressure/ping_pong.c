/* Two processes on one CPU wake each other through pipes: two context switches per round.
 * Prints the cost of a round in nanoseconds, the median of many short batches.
 * usage: ping_pong CPU */
#define _GNU_SOURCE
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>

enum { BATCHES = 400, ROUNDS = 200 };

static double now_ns(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (double)now.tv_sec * 1e9 + (double)now.tv_nsec;
}

static int compare(const void *a, const void *b)
{
	const double x = *(const double *)a, y = *(const double *)b;

	return (x > y) - (x < y);
}

static int pass(int from, int to)
{
	char byte;

	return read(from, &byte, 1) == 1 && write(to, &byte, 1) == 1;
}

int main(int argc, char **argv)
{
	int there[2], back[2];
	double batch[BATCHES];
	cpu_set_t cpu;

	CPU_ZERO(&cpu);
	CPU_SET(argc > 1 ? atoi(argv[1]) : 0, &cpu);
	if (sched_setaffinity(0, sizeof(cpu), &cpu) || pipe(there) || pipe(back))
		return 1;
	const pid_t child = fork();
	if (child == 0) {
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		while (pass(there[0], back[1]))
			;
		_exit(0);
	}
	for (int i = 0; i < BATCHES; i++) {
		const double start = now_ns();

		for (int k = 0; k < ROUNDS; k++) {
			char byte = 0;

			if (write(there[1], &byte, 1) != 1 || read(back[0], &byte, 1) != 1)
				return 1;
		}
		batch[i] = (now_ns() - start) / ROUNDS;
	}
	kill(child, SIGKILL);
	qsort(batch, BATCHES, sizeof(batch[0]), compare);
	printf("%.0f\n", batch[BATCHES / 2]);
	return 0;
}
