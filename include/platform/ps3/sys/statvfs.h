/* PSL1GHT ships no <sys/statvfs.h>; see src/platform/ps3/ps3_compat.c. */
#ifndef PS3_SYS_STATVFS_H
#define PS3_SYS_STATVFS_H

#include <stdint.h>

/* Only the fields lv2 can answer: it reports free space, not the total. */
struct statvfs {
  unsigned long f_bsize;
  unsigned long f_frsize;
  uint64_t f_blocks;
  uint64_t f_bfree;
  uint64_t f_bavail;
};

int statvfs(const char *path, struct statvfs *out);

#endif
