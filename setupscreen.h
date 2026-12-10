/*
 *  setupscreen.h - The first-start setup: where the games, the music and
 *  the voices are, and a few basic choices.
 *
 *  Copyright (C) 2026 Britannia Relit.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef SETUPSCREEN_H
#define SETUPSCREEN_H

class Game_window;

namespace Setup_screen {
// The screen can be drawn (it needs FreeType and the bundled fonts, not the
// games' own files).
bool available();
// The player hasn't been through the setup yet.
bool wanted();
// Show the setup.  'first_run' offers Quit instead of Cancel.  Returns true
// when the settings were saved; the game list (gamemanager) has then been
// rebuilt.  Throws quit_exception when the player quits.
bool run(Game_window* gwin, bool first_run);
}    // namespace Setup_screen

#endif
