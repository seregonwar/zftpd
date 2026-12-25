/* PSL1GHT has no mmap(): serve the anonymous buffers zftpd maps from the heap. */
#ifndef PS3_SYS_MMAN_H
#define PS3_SYS_MMAN_H

#include <malloc.h>
#include <stdlib.h>
#include <sys/types.h>

#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_PRIVATE 2
#define MAP_ANONYMOUS 0x1000
#define MAP_FAILED ((void *)-1)

static inline void *mmap(void *addr, size_t length, int prot, int flags, int fd,
                         off_t offset) {
  (void)addr;
  (void)prot;
  (void)flags;
  (void)fd;
  (void)offset;
  void *memory = memalign(4096U, length);
  return (memory != NULL) ? memory : MAP_FAILED;
}

static inline int munmap(void *addr, size_t length) {
  (void)length;
  free(addr);
  return 0;
}

#endif
