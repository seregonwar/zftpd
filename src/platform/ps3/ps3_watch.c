/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_watch.c
 * @brief Log of the program, and a way out when the main thread stops
 */

#include "ps3_watch.h"
#include "ftp_config.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/process.h>
#include <sys/stat.h>
#include <sys/systime.h>
#include <unistd.h>

#define LOG_MAX (64 * 1024)
#define WATCH_SECONDS 20U /* a USB disk may need 10 to spin up */
/* A new version tries every step again. */
#define SKIP_PATH "/dev_hdd0/zftpd-skip-" RELEASE_VERSION "-%s"

static const char *const g_names[STEP_COUNT] = {
    [STEP_NONE] = "none",       [STEP_SYSTEM] = "system",
    [STEP_LOADER] = "loader",  
    [STEP_CONTROLLER] = "controller", [STEP_ADDRESS] = "address",
    [STEP_DRIVES] = "drives",   [STEP_CLIENTS] = "clients",
    [STEP_DRAW] = "draw",       [STEP_SHOW] = "show"};
static atomic_uint g_step;  /* what the main thread is doing */
static atomic_uint g_beats; /* moves at every step */

void ps3_log(const char *format, ...) {
  struct stat st;
  int full = (stat(PS3_LOG_PATH, &st) == 0) && (st.st_size > LOG_MAX);
  FILE *file = fopen(PS3_LOG_PATH, full ? "w" : "a");
  if (file == NULL) return;
  fprintf(file, "%6u ms  ", (unsigned)((u64)sysGetSystemTime() / 1000U % 1000000U));
  va_list args;
  va_start(args, format);
  (void)vfprintf(file, format, args);
  va_end(args);
  fputc('\n', file);
  (void)fclose(file);
}

static void skip_path(char *out, size_t size, unsigned step) {
  (void)snprintf(out, size, SKIP_PATH, g_names[step]);
}

static void *watch(void *unused) {
  (void)unused;
  unsigned seen = 0, still = 0;
  for (;;) {
    sleep(1);
    unsigned beats = atomic_load(&g_beats), step = atomic_load(&g_step);
    still = ((beats == seen) && (step != STEP_NONE)) ? still + 1U : 0U;
    seen = beats;
    if (still != WATCH_SECONDS) continue;

    char path[96];
    struct stat st;
    skip_path(path, sizeof(path), step);
    ps3_log("STOPPED at %s", g_names[step]);
    /* Leaving again would not help, and FTP still works. */
    if (stat(path, &st) == 0) continue;
    FILE *file = fopen(path, "w");
    if (file == NULL) continue; /* or every start would end here */
    (void)fclose(file);
    ps3_log("leaving: start zftpd again");
    sysProcessExit(EXIT_FAILURE);
  }
  return NULL;
}

void ps3_watch_start(void) {
  pthread_t thread;
  int rc = pthread_create(&thread, NULL, watch, NULL);
  if (rc != 0) ps3_log("no watch thread: %d", rc);
}

int ps3_step(ps3_step_t step) {
  static enum { UNKNOWN, GOOD, SKIPPED } states[STEP_COUNT];
  atomic_store(&g_step, (unsigned)step);
  (void)atomic_fetch_add(&g_beats, 1U);
  if (states[step] == UNKNOWN) {
    char path[96];
    struct stat st;
    skip_path(path, sizeof(path), (unsigned)step);
    states[step] = (stat(path, &st) == 0) ? SKIPPED : GOOD;
    ps3_log("step %s%s", g_names[step],
            (states[step] == SKIPPED) ? ": it stopped zftpd last time" : "");
  }
  return states[step] == GOOD;
}
