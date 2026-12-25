/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file event_loop_poll.c
 * @brief Event loop implementation using poll() (PS3)
 */

#include "event_loop.h"
#include <errno.h>
#include <net/poll.h>
#include <pthread.h>
#include <stddef.h>
#include <string.h>

#define MAX_HANDLERS 128
#define POLL_TIMEOUT_MS 1000

typedef struct {
  event_callback_t callback; /* NULL = unused slot */
  void *data;
  int fd;
  uint32_t events;
} handler_t;

struct event_loop {
  pthread_mutex_t lock; /* handlers: the HTTP listener is stopped from main */
  volatile int running;
  int in_use;
  handler_t handlers[MAX_HANDLERS];
};

static event_loop_t g_event_loop = {.lock = PTHREAD_MUTEX_INITIALIZER};

static handler_t *find_handler(event_loop_t *loop, int fd) {
  for (size_t i = 0; i < MAX_HANDLERS; i++) {
    handler_t *handler = &loop->handlers[i];
    if ((handler->callback != NULL) && (handler->fd == fd)) return handler;
  }
  return NULL;
}

event_loop_t *event_loop_create(void) {
  if (g_event_loop.in_use == 0) {
    memset(g_event_loop.handlers, 0, sizeof(g_event_loop.handlers));
    g_event_loop.running = 1;
    g_event_loop.in_use = 1;
  }
  return &g_event_loop;
}

void event_loop_destroy(event_loop_t *loop) {
  if (loop != NULL) loop->in_use = 0;
}

int event_loop_add(event_loop_t *loop, int fd, uint32_t events,
                   event_callback_t callback, void *data) {
  if ((loop == NULL) || (fd < 0) || (callback == NULL)) return -1;

  (void)pthread_mutex_lock(&loop->lock);
  handler_t *slot = find_handler(loop, fd);
  for (size_t i = 0; (slot == NULL) && (i < MAX_HANDLERS); i++) {
    if (loop->handlers[i].callback == NULL) slot = &loop->handlers[i];
  }
  if (slot != NULL) {
    slot->callback = callback;
    slot->data = data;
    slot->fd = fd;
    slot->events = events;
  }
  (void)pthread_mutex_unlock(&loop->lock);
  return (slot != NULL) ? 0 : -1;
}

int event_loop_modify(event_loop_t *loop, int fd, uint32_t events) {
  if (loop == NULL) return -1;
  (void)pthread_mutex_lock(&loop->lock);
  handler_t *handler = find_handler(loop, fd);
  if (handler != NULL) handler->events = events;
  (void)pthread_mutex_unlock(&loop->lock);
  return (handler != NULL) ? 0 : -1;
}

int event_loop_remove(event_loop_t *loop, int fd) {
  if (loop == NULL) return -1;
  (void)pthread_mutex_lock(&loop->lock);
  handler_t *handler = find_handler(loop, fd);
  if (handler != NULL) handler->callback = NULL;
  (void)pthread_mutex_unlock(&loop->lock);
  return 0;
}

int event_loop_run(event_loop_t *loop) {
  if (loop == NULL) return -1;

  while (loop->running != 0) {
    struct pollfd fds[MAX_HANDLERS];
    nfds_t count = 0;
    (void)pthread_mutex_lock(&loop->lock);
    for (size_t i = 0; i < MAX_HANDLERS; i++) {
      const handler_t *handler = &loop->handlers[i];
      if (handler->callback == NULL) continue;
      fds[count].fd = handler->fd;
      fds[count].events = 0;
      if ((handler->events & EVENT_READ) != 0U) fds[count].events |= POLLIN;
      if ((handler->events & EVENT_WRITE) != 0U) fds[count].events |= POLLOUT;
      fds[count].revents = 0;
      count++;
    }
    (void)pthread_mutex_unlock(&loop->lock);

    int ready = poll(fds, count, POLL_TIMEOUT_MS);
    if (ready < 0) {
      if (errno == EINTR) continue;
      return -1;
    }

    for (nfds_t i = 0; (ready > 0) && (i < count) && (loop->running != 0); i++) {
      if (fds[i].revents == 0) continue;
      uint32_t events = 0;
      if ((fds[i].revents & POLLIN) != 0) events |= EVENT_READ;
      if ((fds[i].revents & POLLOUT) != 0) events |= EVENT_WRITE;
      if ((fds[i].revents & (POLLERR | POLLNVAL)) != 0) events |= EVENT_ERROR;
      /* Let pending data be read first; the read then reports the close. */
      if (((fds[i].revents & POLLHUP) != 0) && (events == 0U)) {
        events = EVENT_CLOSE;
      }

      /* An earlier callback may have removed this handler. */
      (void)pthread_mutex_lock(&loop->lock);
      const handler_t *found = find_handler(loop, fds[i].fd);
      handler_t handler = {0};
      if (found != NULL) handler = *found;
      (void)pthread_mutex_unlock(&loop->lock);
      if (handler.callback == NULL) continue;

      if (handler.callback(fds[i].fd, events, handler.data) < 0) {
        (void)event_loop_remove(loop, fds[i].fd);
      }
    }
  }
  return 0;
}

void event_loop_stop(event_loop_t *loop) {
  if (loop != NULL) loop->running = 0;
}
