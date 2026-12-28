/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

#ifndef PS3_UI_H
#define PS3_UI_H

#include "ftp_types.h"

#include <stdatomic.h>

/* Bytes over every socket since the start (see ps3_compat.c). */
extern atomic_uint_fast64_t ps3_net_sent;
extern atomic_uint_fast64_t ps3_net_received;

typedef enum {
  PS3_UI_STAY,
  PS3_UI_QUIT,
  PS3_UI_TO_BACKGROUND,  /* hand over to the plugin of the XMB */
  PS3_UI_STOP_BACKGROUND /* unload the plugin */
} ps3_ui_choice_t;

/** The sentence in the language of the console; English when it is another. */
const char *ps3_text(const char *english, const char *portuguese,
                     const char *italian)
    __attribute__((format_arg(1), format_arg(2), format_arg(3)));

/**
 * Read the controller and refresh the zftpd screen; call it often.
 *
 * @param server       The running server.  NULL with an error when it failed
 *                     to start, NULL without when zftpd runs in the XMB.
 * @param web_running  Whether the web file manager is up.
 * @param error        What went wrong, NULL when all is well.
 * @return What the user has chosen, PS3_UI_STAY most of the time.
 */
ps3_ui_choice_t ps3_ui_update(ftp_server_context_t *server, int web_running,
                              const char *error);

#endif /* PS3_UI_H */
