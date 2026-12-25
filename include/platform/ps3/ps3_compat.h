/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_compat.h
 * @brief POSIX declarations the PSL1GHT newlib does not provide
 *
 * Force-included in every TARGET=ps3 unit (see Makefile); implemented in
 * src/platform/ps3/ps3_compat.c.
 */

#ifndef PS3_COMPAT_H
#define PS3_COMPAT_H

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC ((clockid_t)4)
#endif

#ifndef ENOTSUP
#define ENOTSUP ENOSYS
#endif

int lstat(const char *path, struct stat *st);
int pthread_mutex_timedlock(pthread_mutex_t *mutex,
                            const struct timespec *deadline);

/* lv2 refuses to rename over an existing file; POSIX replaces it. */
int ps3_rename(const char *from, const char *to);
#define rename ps3_rename

#endif /* PS3_COMPAT_H */
