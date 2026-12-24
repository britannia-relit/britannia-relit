/*
 *  townsfolk.h - Extra townspeople: NPCs listed in data/townsfolk.txt are
 *  added to the game when it is set up, if they are not there yet.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 *
 *  Each entry names a person, the figure (shape) they wear, an existing
 *  NPC whose abilities and temper they share, and their day: what they do
 *  from which hour and where. A person is matched by name, so once added
 *  they live on in the save like any other NPC (with their own schedule
 *  in the saved schedule.dat). A person whose figure is missing (a shape
 *  number past the shapes loaded) is left out with a message.
 */
#ifndef TOWNSFOLK_H
#define TOWNSFOLK_H

#include <iosfwd>

namespace Townsfolk {
// Add the listed people who are missing (if config/gameplay/townsfolk is
// 'yes'). Call once the NPCs are read.
void ensure();
// Print the listed people and where they are (dev command).
void report(std::ostream& out);
}    // namespace Townsfolk

#endif
