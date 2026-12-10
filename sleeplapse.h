/*
 *  sleeplapse.h - Sleeping as a time-lapse: the sun runs on to the hour the
 *  party wakes, instead of the screen going black while the clock jumps.
 *
 *  Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2
 *  or later, like Exult.
 *
 *  The game's sleep usecode (0x622, in a bed or on a bedroll) fades to
 *  black, advances the clock by the hours asked for at once, and leaves a
 *  script on the bed that fades back in and wakes the party some 33 ticks
 *  later. While that usecode runs (Sleep_schedule calls it between
 *  begin_nap() and end_nap()), the fade out is skipped, the hours are kept
 *  instead of jumping, and once it's done the clock runs on over a few
 *  seconds (eased in and out) with the Avatar asleep in view. The bed's
 *  wake-up script waits until the lapse is over; the fade in it starts is
 *  skipped too. A click or a key hurries it (not in its
 *  first second, which may be the click past "Pleasant dreams.").
 *
 *  On a bedroll the party camps: a campfire is laid at its foot, the
 *  companions walk over and lie down round it, and then it's lit (not
 *  before, so no one walks through flames). It burns out towards morning
 *  (it's a temporary object), and they're up when the Avatar is woken.
 *
 *  config/gameplay/sleep_timelapse_seconds: seconds for a night of 8 hours
 *  (default 10; shorter and longer sleeps scale, 3 seconds at the least);
 *  0 sleeps the old way. config/gameplay/camp_timelapse_seconds: the same
 *  for a night camped on a bedroll (default 20: by the fire it's slower).
 *  Black Gate only (Serpent Isle's sleep has dreams).
 */
#ifndef SLEEPLAPSE_H
#define SLEEPLAPSE_H

class Game_object;

namespace Sleep_lapse {
// Around the sleep usecode's call (Sleep_schedule).
void begin_nap();
void end_nap(Game_object* bed);

// From the fade_palette and advance_time intrinsics: true when the sleep
// takes the fade (out, or the matching in) or the clock's advance over.
bool take_fade(bool fade_in);
bool take_advance(int minutes);

bool running();
void hurry();    // A click or a key: finish within a second.

// Seconds of drift the clouds' shadows are ahead of the shader's clock
// (they race over the land during a lapse).
float cloud_time();

// Dev script: the Avatar goes to sleep in the nearest bed (within 'dist'
// tiles), as when double-clicking it. False if there's none.
bool nap_nearest(int dist);
}    // namespace Sleep_lapse

#endif
