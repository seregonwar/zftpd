/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_plugin.c
 * @brief zftpd.sprx: the FTP server inside the XMB, alive during games
 *
 * Cobra or HEN load the module into the XMB process.  The server is the one
 * the program uses, with smaller buffers: the XMB has little memory to spare.
 * Nothing of ours may outlive module_stop, or the XMB crashes on unloaded code.
 */

#include "ftp_server.h"
#include "ps3_background.h"

#include <sys/moduleexport.h>
#include <sys/systime.h>
#include <vsh/plugin.h>
#include <vsh/vsh.h>

int plugin_start(size_t size, void *args);
int plugin_stop(size_t size, void *args);

SYS_MODULE_INFO(zftpd, 0, 1, 0);
SYS_MODULE_START(plugin_start);
SYS_MODULE_STOP(plugin_stop);
SYS_MODULE_HEAP_SIZE(256 * 1024);

static ftp_server_context_t g_server;
static vsh_plugin_thread g_worker;

static void run(vsh_plugin_thread *worker) {
  /* The program that loaded us holds the port until it quits. */
  int tries = 0;
  ftp_error_t err;
  for (;;) {
    err = ftp_server_init(&g_server, "0.0.0.0", FTP_DEFAULT_PORT, "/");
    if (err == FTP_OK) {
      err = ftp_server_start(&g_server);
      if (err == FTP_OK) break;
      ftp_server_cleanup(&g_server);
    }
    if (++tries == 60) vshNotify("zftpd could not start in the background");
    for (int i = 0; i < 10; i++) {
      if (vshPluginShouldStop(worker)) return;
      (void)sysUsleep(100000);
    }
  }

  char text[64];
  (void)snprintf(text, sizeof(text), "zftpd is running: FTP on port %u",
                 (unsigned)FTP_DEFAULT_PORT);
  vshNotify(text);
  while (!vshPluginShouldStop(worker)) (void)sysUsleep(100000);

  ftp_server_disconnect_clients(&g_server);
  ftp_server_stop(&g_server);
  while (ps3_thread_count() != 0) (void)sysUsleep(100000);
  (void)sysUsleep(100000); /* the last thread's way out of our code */
  ftp_server_cleanup(&g_server);
}

/* The loader's thread has no thread-local storage (r13 is 0), but newlib runs
 * on it before plugin_start and after plugin_stop, and the system's locks read
 * the thread's id from there.  Give it an area with a made-up id: no other
 * thread of ours is alive at either time.  Priority 101 is before newlib. */
#define TLS_BASE 0x7030U /* r13 minus the area's address */
__attribute__((constructor(101))) static void loader_thread_storage(void) {
  static u32 area[64] = {[1] = 1}; /* the id is the second word */
  uintptr_t r13;
  __asm__("mr %0, 13" : "=r"(r13));
  if (r13 < 0x10000U) {
    __asm__ volatile("mr 13, %0" : : "r"((u64)(uintptr_t)area + TLS_BASE));
  }
}

/* Both run on the loader's thread, which has a 4 KB stack. */
int plugin_start(size_t size, void *args) {
  (void)size;
  (void)args;
  s32 rc = vshPluginThreadStart(&g_worker, run, 1500, 0x8000, PS3_PLUGIN_NAME);
  return (rc == 0) ? SYS_PRX_RESIDENT : SYS_PRX_NO_RESIDENT;
}

int plugin_stop(size_t size, void *args) {
  (void)size;
  (void)args;
  loader_thread_storage();
  vshPluginThreadStop(&g_worker);
  return SYS_PRX_STOP_OK;
}
