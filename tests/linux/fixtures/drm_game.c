/*
 * A game reduced to the one request that the NVIDIA driver makes for each frame, on any DRM device: the device refuses
 * it, but the kernel has passed through drm_ioctl(), which is all that the capture sees.
 * usage: drm_game DEVICE FRAMES STALL_FRAME TRUTH_FILE    60 frames per second; the stalled one comes 100 ms late
 * TRUTH_FILE gets the CLOCK_MONOTONIC time just before and just after each request, in ns.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define NVIDIA_EXPORT_TO_SYNCOBJ_POINT 0x4018645dUL
#define OTHER_REQUEST 0x4018645eUL /* the next command of the same driver: not a frame */
#define SECOND 1000000000L
#define FRAME_NS (SECOND / 60)
#define STALL_NS 100000000L

static long long now_ns(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (long long)now.tv_sec * SECOND + now.tv_nsec;
}

int main(int argc, char **argv)
{
	char argument[64] = {0};
	struct timespec next;
	FILE *truth;
	int device, frames, stall;

	if (argc != 5)
		return 2;
	device = open(argv[1], O_RDWR | O_CLOEXEC);
	frames = atoi(argv[2]);
	stall = atoi(argv[3]);
	truth = fopen(argv[4], "w");
	if (device < 0 || !truth) {
		perror("drm_game");
		return 1;
	}
	clock_gettime(CLOCK_MONOTONIC, &next);
	for (int i = 0; i < frames; i++) {
		long long before;

		next.tv_nsec += FRAME_NS + (i == stall ? STALL_NS : 0);
		while (next.tv_nsec >= SECOND) {
			next.tv_nsec -= SECOND;
			next.tv_sec++;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
		ioctl(device, OTHER_REQUEST, argument);
		before = now_ns();
		ioctl(device, NVIDIA_EXPORT_TO_SYNCOBJ_POINT, argument);
		fprintf(truth, "%lld %lld\n", before, now_ns());
	}
	return fclose(truth) != 0;
}
