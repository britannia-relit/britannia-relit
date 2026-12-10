/*
 *  introvideo.h - A video played before a game's own intro.
 *
 *  Copyright (C) 2026  Britannia Relit
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 */

#ifndef INTROVIDEO_H
#define INTROVIDEO_H

#include <string>

/*
 *  Play <name>.mpg (MPEG-1 video, any audio in it ignored) with <name>.ogg
 *  as its soundtrack, looked for in <PATCH> and then <DATA>.  Nothing
 *  happens when the video is missing or config/gameplay/intro_video is
 *  "no".  Only Escape skips it, and with it the rest of the intro.
 *
 *  Output: false if the rest of the intro should be skipped.
 */
bool play_intro_video(const std::string& name);

#endif
