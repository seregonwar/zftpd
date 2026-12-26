/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_plugin_net.c
 * @brief The BSD socket calls of the XMB plugin, on the console's sys_net
 *
 * PSL1GHT has these too, but in one object with a 340 KB table of port names:
 * too much for the XMB.  Only the calls the FTP server makes are here.
 */

#include "ps3_compat.h"

#include <net/net.h>
#include <net/poll.h>
#include <net/socket.h>
#include <sys/socket.h>

/* PSL1GHT marks sockets with a high bit, for close(), read() and write(). */
#define RAW(fd) ((fd) & ~SOCKET_FD_MASK)

static int fail(void) {
  static const struct {
    uint8_t net;
    uint8_t posix;
  } codes[] = {{NET_EINTR, EINTR},           {NET_EBADF, EBADF},
               {NET_ENOMEM, ENOMEM},         {NET_EACCES, EACCES},
               {NET_EINVAL, EINVAL},         {NET_EMFILE, EMFILE},
               {NET_EPIPE, EPIPE},           {NET_EAGAIN, EAGAIN},
               {NET_EINPROGRESS, EINPROGRESS}, {NET_EALREADY, EALREADY},
               {NET_EADDRINUSE, EADDRINUSE}, {NET_EADDRNOTAVAIL, EADDRNOTAVAIL},
               {NET_ENETDOWN, ENETDOWN},     {NET_ENETUNREACH, ENETUNREACH},
               {NET_ECONNABORTED, ECONNABORTED}, {NET_ECONNRESET, ECONNRESET},
               {NET_ENOBUFS, ENOBUFS},       {NET_EISCONN, EISCONN},
               {NET_ENOTCONN, ENOTCONN},     {NET_ETIMEDOUT, ETIMEDOUT},
               {NET_ECONNREFUSED, ECONNREFUSED}, {NET_EHOSTUNREACH, EHOSTUNREACH}};
  int code = net_errno;
  errno = EIO;
  for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
    if (codes[i].net == code) errno = codes[i].posix;
  }
  return -1;
}

static int check(int result) { return (result < 0) ? fail() : result; }

int socket(int domain, int type, int protocol) {
  int fd = netSocket(domain, type, protocol);
  return (fd < 0) ? fail() : (fd | SOCKET_FD_MASK);
}

int accept(int fd, struct sockaddr *address, socklen_t *length) {
  int client = netAccept(RAW(fd), address, length);
  return (client < 0) ? fail() : (client | SOCKET_FD_MASK);
}

int bind(int fd, const struct sockaddr *address, socklen_t length) {
  return check(netBind(RAW(fd), address, length));
}

int connect(int fd, const struct sockaddr *address, socklen_t length) {
  return check(netConnect(RAW(fd), address, length));
}

int listen(int fd, int backlog) { return check(netListen(RAW(fd), backlog)); }

ssize_t send(int fd, const void *data, size_t size, int flags) {
  return check((int)netSend(RAW(fd), data, size, flags));
}

ssize_t recv(int fd, void *data, size_t size, int flags) {
  return check((int)netRecv(RAW(fd), data, size, flags));
}

int shutdown(int fd, int how) { return check(netShutdown(RAW(fd), how)); }

int closesocket(int fd); /* called by close() in PSL1GHT */
int closesocket(int fd) { return check(netClose(RAW(fd))); }

int getsockname(int fd, struct sockaddr *address, socklen_t *length) {
  return check(netGetSockName(RAW(fd), address, length));
}

int getsockopt(int fd, int level, int name, void *value, socklen_t *length) {
  return check(netGetSockOpt(RAW(fd), level, name, value, length));
}

int setsockopt(int fd, int level, int name, const void *value, socklen_t length) {
  return check(netSetSockOpt(RAW(fd), level, name, value, length));
}

int poll(struct pollfd fds[], nfds_t count, int timeout) {
  for (nfds_t i = 0; i < count; i++) fds[i].fd = RAW(fds[i].fd);
  int ready = netPoll(fds, count, timeout);
  for (nfds_t i = 0; i < count; i++) fds[i].fd |= SOCKET_FD_MASK;
  return check(ready);
}
