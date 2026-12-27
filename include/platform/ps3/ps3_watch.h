/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_watch.h
 * @brief Log of the program, and a way out when the main thread stops
 *
 * Only a console shows some faults, and with a black screen the user can only
 * cut the power.  The main thread names what it is about to do; when it stays
 * there for WATCH_SECONDS, zftpd logs the step and leaves.  The next start of
 * the same version skips that step.
 */

#ifndef PS3_WATCH_H
#define PS3_WATCH_H

/* Readable over FTP even when nothing shows on the screen. */
#define PS3_LOG_PATH "/dev_hdd0/zftpd-log.txt"

typedef enum {
  STEP_NONE, /* not watched: work that may take long */
  STEP_SYSTEM,
  STEP_LOADER,
  STEP_CONTROLLER,
  STEP_ADDRESS,
  STEP_DRIVES,
  STEP_CLIENTS,
  STEP_DRAW,
  STEP_SHOW,
  STEP_COUNT
} ps3_step_t;

void ps3_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Start watching.  Call once, from the main thread. */
void ps3_watch_start(void);

/** The main thread is about to do @p step.
 *  @return 0 when it stopped zftpd last time and should be skipped. */
int ps3_step(ps3_step_t step);

#endif /* PS3_WATCH_H */
