/* Direct 4 KiB writes in shuffled order: neighbours meet, and merge, in the disk scheduler. */
#ifndef DIRECT_IO_H
#define DIRECT_IO_H

void write_shuffled(const char *device, int rounds);

#endif /* DIRECT_IO_H */
