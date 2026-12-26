/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

/**
 * @file ps3_background.h
 * @brief Keep zftpd running after the program quits, as a plugin of the XMB
 */

#ifndef PS3_BACKGROUND_H
#define PS3_BACKGROUND_H

#define PS3_PLUGIN_NAME "zftpd" /* also in SYS_MODULE_INFO */

/** 1 when the console can load our plugin: HEN or Cobra, and the .pkg. */
int ps3_background_available(void);

/** The slot our plugin runs in, 0 when it is not loaded. */
int ps3_background_slot(void);

/** Load the plugin. It takes the FTP port once this program lets it go. */
int ps3_background_start(void);

/** Stop and unload the plugin. */
int ps3_background_stop(void);

/** Threads made by pthread_create() still alive (plugin build only). */
int ps3_thread_count(void);

#endif /* PS3_BACKGROUND_H */
