/* PSL1GHT has no mmap(): serve the anonymous buffers zftpd maps from the heap.
 * The plugin asks the system instead: its heap is tiny, and what it does not
 * use must stay free for the XMB. */
#ifndef PS3_SYS_MMAN_H
#define PS3_SYS_MMAN_H

#include <errno.h>
#include <malloc.h>
#include <stdlib.h>
#include <sys/memory.h>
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
#ifdef PS3_PLUGIN
  sys_mem_addr_t memory = 0;
  if (sysMemoryAllocate((length + 0xFFFFU) & ~(size_t)0xFFFFU,
                        SYS_MEMORY_PAGE_SIZE_64K, &memory) != 0) {
    errno = ENOMEM;
    return MAP_FAILED;
  }
  return (void *)(uintptr_t)memory;
#else
  void *memory = memalign(4096U, length);
  return (memory != NULL) ? memory : MAP_FAILED;
#endif
}

static inline int munmap(void *addr, size_t length) {
  (void)length;
#ifdef PS3_PLUGIN
  (void)sysMemoryFree((sys_mem_addr_t)(uintptr_t)addr);
#else
  free(addr);
#endif
  return 0;
}

#endif
