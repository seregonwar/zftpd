/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_background.c
 * @brief Load and unload zftpd.sprx through the plugin loader of HEN and Cobra
 *
 * The loader adds system call 8 to the console.  Opcodes and slots as in
 * PS3HEN's payload/syscall8.h and webMAN MOD's cobra/syscall8.h.
 */

#include "ps3_background.h"
#include "ps3_watch.h"

#include <ppu-lv2.h>
#include <string.h>

#define PLUGIN_PATH "/dev_hdd0/game/ZFTPD0001/USRDIR/zftpd.sprx"

#define LOADER 8
#define LOAD_PLUGIN 0x1EE7
#define UNLOAD_PLUGIN 0x364F
#define PS3MAPI 0x7777
#define GET_PLUGIN_INFO 0x0047

#define LAST_SLOT 6 /* slot 0 belongs to the loader */
#define SLOT_EMPTY ((s32)0x80010006)

/* The loader copies the name without its final zero. */
static s32 plugin_info(int slot, char name[32]) {
  char file[512];
  memset(name, 0, 32);
  memset(file, 0, sizeof(file));
  lv2syscall5(LOADER, PS3MAPI, GET_PLUGIN_INFO, (u64)slot,
              (u64)(uintptr_t)name, (u64)(uintptr_t)file);
  return_to_user_prog(s32);
}

int ps3_background_available(void) {
  struct stat st;
  char name[32];
  if (stat(PLUGIN_PATH, &st) != 0) return 0;
  s32 rc = plugin_info(LAST_SLOT, name);
  return (rc == SLOT_EMPTY) || ((rc == 0) && (name[0] != '\0'));
}

int ps3_background_slot(void) {
  char name[32];
  for (int slot = 1; slot <= LAST_SLOT; slot++) {
    if ((plugin_info(slot, name) == 0) && (strcmp(name, PS3_PLUGIN_NAME) == 0)) {
      return slot;
    }
  }
  return 0;
}

static s32 load_plugin(int slot) {
  static const char path[] = PLUGIN_PATH;
  lv2syscall5(LOADER, LOAD_PLUGIN, (u64)slot, (u64)(uintptr_t)path, 0, 0);
  return_to_user_prog(s32);
}

int ps3_background_start(void) {
  char name[32];
  /* From the last slot down: the list file fills them from the first. */
  for (int slot = LAST_SLOT; slot >= 1; slot--) {
    if (plugin_info(slot, name) == SLOT_EMPTY) {
      s32 rc = load_plugin(slot);
      ps3_log("plugin: slot %d, load %08x", slot, (unsigned)rc);
      return (rc == 0) ? 0 : -1;
    }
  }
  return -1;
}

int ps3_background_stop(void) {
  int slot = ps3_background_slot();
  if (slot == 0) return 0;
  lv2syscall2(LOADER, UNLOAD_PLUGIN, (u64)slot);
  s32 rc = (s32)p1;
  ps3_log("plugin: slot %d, unload %08x", slot, (unsigned)rc);
  return (rc == 0) ? 0 : -1;
}
