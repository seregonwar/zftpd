/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_screen.c
 * @brief System message dialog over a black frame
 *
 * The console draws its dialogs and the XMB on top of the frames a program
 * presents: with none, the screen stays black and the PS button seems dead.
 */

#include "ps3_screen.h"

#include <io/pad.h>
#include <malloc.h>
#include <rsx/rsx.h>
#include <string.h>
#include <sysutil/msg.h>
#include <sysutil/video.h>

#define HOST_SIZE (1024U * 1024U)
#define COMMAND_SIZE (512U * 1024U)

static gcmContextData *g_context = NULL;
static volatile int g_closed = 0;

static void on_button(msgButton button, void *user) {
  (void)user;
  if (button == MSG_DIALOG_BTN_OK) g_closed = 1;
}

int ps3_screen_open(void) {
  videoState state;
  videoResolution resolution;
  if ((videoGetState(0, 0, &state) != 0) ||
      (videoGetResolution(state.displayMode.resolution, &resolution) != 0)) {
    return -1;
  }

  void *host = memalign(HOST_SIZE, HOST_SIZE);
  if (host == NULL) return -1;
  if (rsxInit(&g_context, COMMAND_SIZE, HOST_SIZE, host) != 0) {
    g_context = NULL;
    free(host);
    return -1;
  }

  u32 pitch = (u32)resolution.width * 4U;
  videoConfiguration config;
  memset(&config, 0, sizeof(config));
  config.resolution = state.displayMode.resolution;
  config.format = VIDEO_BUFFER_FORMAT_XRGB;
  config.pitch = pitch;

  u32 size = pitch * resolution.height;
  u32 *frame = rsxMemalign(64, size);
  u32 offset = 0;
  if ((frame == NULL) || (rsxAddressToOffset(frame, &offset) != 0) ||
      (videoConfigure(0, &config, NULL, 0) != 0)) {
    g_context = NULL;
    return -1;
  }
  /* Not memset(): it may use dcbz, which faults on uncached video memory. */
  for (u32 i = 0; i < size / 4U; i++) ((volatile u32 *)frame)[i] = 0;

  gcmSetFlipMode(GCM_FLIP_VSYNC);
  (void)gcmSetDisplayBuffer(0, offset, pitch, resolution.width, resolution.height);
  gcmResetFlipStatus();
  (void)gcmSetFlip(g_context, 0);
  rsxFlushBuffer(g_context);
  gcmSetWaitFlip(g_context);
  (void)ioPadInit(7);
  return 0;
}

void ps3_screen_show(const char *message) {
  if (g_context == NULL) return;
  g_closed = 0;
  (void)msgDialogOpen2(MSG_DIALOG_NORMAL | MSG_DIALOG_BTN_TYPE_OK |
                           MSG_DIALOG_DISABLE_CANCEL_ON,
                       message, on_button, NULL, NULL);
}

int ps3_screen_update(void) {
  if ((g_context != NULL) && (gcmGetFlipStatus() == 0U)) {
    gcmResetFlipStatus();
    (void)gcmSetFlip(g_context, 0);
    rsxFlushBuffer(g_context);
    gcmSetWaitFlip(g_context);
  }
  return g_closed;
}

void ps3_screen_close(void) {
  if (g_context == NULL) return;
  (void)msgDialogAbort();
  gcmSetWaitFlip(g_context);
  rsxFinish(g_context, 1);
  g_context = NULL;
}
