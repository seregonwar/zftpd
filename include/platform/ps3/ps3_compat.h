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
#include <netinet/in.h>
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

/* The console has no IPv6 stack: these types only let shared address code
 * compile, and inet_pton() rejects the family at run time. */
#define IPPROTO_IPV6 41
#define IPV6_V6ONLY 27
#define INET6_ADDRSTRLEN 46
struct in6_addr {
  uint8_t s6_addr[16];
};
struct sockaddr_in6 {
  uint8_t sin6_len;
  sa_family_t sin6_family;
  in_port_t sin6_port;
  uint32_t sin6_flowinfo;
  struct in6_addr sin6_addr;
  uint32_t sin6_scope_id;
};
struct sockaddr_storage {
  uint8_t ss_len;
  sa_family_t ss_family;
  uint8_t ss_data[126];
} __attribute__((aligned(8)));

int lstat(const char *path, struct stat *st);
int ps3_fstat(int fd, struct stat *st);
#define fstat ps3_fstat
int kill(pid_t pid, int signal_number);
int pthread_mutex_timedlock(pthread_mutex_t *mutex,
                            const struct timespec *deadline);

/* lv2 refuses to rename over an existing file; POSIX replaces it. */
int ps3_rename(const char *from, const char *to);
#define rename ps3_rename

/* This newlib does not know %zu/%zx: it prints them literally and every later
 * argument shifts.  size_t is a long here, so the wrapper rewrites z to l. */
int ps3_snprintf(char *out, size_t size, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
#define snprintf ps3_snprintf

#endif /* PS3_COMPAT_H */
