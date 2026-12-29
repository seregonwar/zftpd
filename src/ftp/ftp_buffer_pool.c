/*
MIT License

Copyright (c) 2026 Seregon

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
/**
 * @file ftp_buffer_pool.h
 * @brief FTP stream buffer pool
 *
 * @author Seregon
 * @version 1.0.0
 *
 * PLATFORMS: FreeBSD (PS4/PS5 kqueue), Linux (epoll)
 * DESIGN: Single-threaded, non-blocking I/O
 *
 */
#include "ftp_buffer_pool.h"

#include "ftp_config.h"
#include <stdatomic.h>
#include <stdint.h>

#ifndef FTP_STREAM_BUFFER_SIZE
#define FTP_STREAM_BUFFER_SIZE 65536U
#endif

#ifndef FTP_STREAM_BUFFER_COUNT
#define FTP_STREAM_BUFFER_COUNT FTP_MAX_SESSIONS
#endif

#ifdef PS3_PLUGIN
/* Fixed buffers would take memory from the XMB, and from starting a game, even
 * when nobody is connected: take one only for the length of a transfer. */
#include <sys/mman.h>

void *ftp_buffer_acquire(void) {
  void *buffer = mmap(NULL, FTP_STREAM_BUFFER_SIZE, PROT_READ | PROT_WRITE,
                      MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
  return (buffer == MAP_FAILED) ? NULL : buffer;
}

void ftp_buffer_release(void *buffer) {
  if (buffer != NULL) (void)munmap(buffer, FTP_STREAM_BUFFER_SIZE);
}
#else
static _Alignas(64) uint8_t
    g_stream_buffers[FTP_STREAM_BUFFER_COUNT][FTP_STREAM_BUFFER_SIZE];
static atomic_uint_fast32_t g_stream_buffer_mask = ATOMIC_VAR_INIT(0U);

/*
 * VULN-06 fix: guard against 1U << i undefined behavior
 *
 *   FTP_MAX_SESSIONS up to 256 is allowed by ftp_config.h,
 *   but the bitmask is uint_fast32_t (may be 32-bit on ARM).
 *   If BUFFER_COUNT > bit width, slots beyond bit 31 are
 *   invisible and those sessions can never acquire a buffer.
 *
 *   This assert fires at compile time if misconfigured.
 */
_Static_assert(FTP_STREAM_BUFFER_COUNT <= (sizeof(uint_fast32_t) * 8U),
               "FTP_STREAM_BUFFER_COUNT exceeds atomic bitmask width "
               "(reduce FTP_MAX_SESSIONS or widen the mask type)");

void *ftp_buffer_acquire(void) {
  for (;;) {
    uint_fast32_t mask = atomic_load(&g_stream_buffer_mask);

    uint_fast32_t found = 0U;
    for (uint_fast32_t i = 0U; i < (uint_fast32_t)FTP_STREAM_BUFFER_COUNT;
         i++) {
      uint_fast32_t bit = 1U << i;
      if ((mask & bit) != 0U) {
        continue;
      }

      uint_fast32_t expected = mask;
      uint_fast32_t desired = mask | bit;
      if (atomic_compare_exchange_strong(&g_stream_buffer_mask, &expected,
                                         desired)) {
        return (void *)g_stream_buffers[i];
      }

      found = 1U;
      break; /* CAS failed, re-read mask from outer loop */
    }

    /*
     * If CAS failed (found==1), the outer loop retries with a fresh mask.
     * If no free slot was found (found==0), check if mask changed
     * since we read it; if unchanged, all buffers are truly occupied.
     */
    if ((found == 0U) && (mask == atomic_load(&g_stream_buffer_mask))) {
      return NULL;
    }
  }
}

void ftp_buffer_release(void *buffer) {
  if (buffer == NULL) {
    return;
  }

  for (uint_fast32_t i = 0U; i < (uint_fast32_t)FTP_STREAM_BUFFER_COUNT; i++) {
    if ((void *)g_stream_buffers[i] == buffer) {
      uint_fast32_t bit = 1U << i;
      (void)atomic_fetch_and(&g_stream_buffer_mask, ~bit);
      return;
    }
  }
}

#endif /* PS3_PLUGIN */

size_t ftp_buffer_size(void) { return (size_t)FTP_STREAM_BUFFER_SIZE; }
