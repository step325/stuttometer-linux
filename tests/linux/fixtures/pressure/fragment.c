/*
 * fragment MEGABYTES: fills memory with small pages and frees every second one, so that no
 * huge page is available without compaction. Prints "ready" and keeps the rest until killed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define PAGE 4096ul

int main(int argc, char **argv)
{
	size_t size = (size_t)(argc > 1 ? atol(argv[1]) : 256) << 20;
	char *memory = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (memory == MAP_FAILED || madvise(memory, size, MADV_NOHUGEPAGE))
		return 1;
	for (size_t at = 0; at < size; at += PAGE)
		memory[at] = 1;
	for (size_t at = 0; at < size; at += 2 * PAGE)
		if (madvise(memory + at, PAGE, MADV_DONTNEED))
			return 1;
	puts("ready");
	fflush(stdout);
	pause();
	return 0;
}
