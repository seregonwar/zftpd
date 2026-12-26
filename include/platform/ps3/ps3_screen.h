/*
 * MIT License — Copyright (c) 2026 SeregonWar
 * See LICENSE for full text.
 */

#ifndef PS3_SCREEN_H
#define PS3_SCREEN_H

/** Take over the display.  @return 0 on success. */
int ps3_screen_open(void);

/** Show a message until the user presses the confirm button. */
void ps3_screen_show(const char *message);

/** Present a frame.  @return 1 once the user has closed the message. */
int ps3_screen_update(void);

void ps3_screen_close(void);

#endif /* PS3_SCREEN_H */
