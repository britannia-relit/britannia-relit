/*
 *  devscript.h - Scripted actions for development and testing.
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
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

#ifndef DEVSCRIPT_H
#define DEVSCRIPT_H

/*
 *  Set EXULT_DEV_SCRIPT to ';'-separated commands and Exult runs them in
 *  order once a game is going (it also skips the splash screens):
 *
 *    wait <ms>            Pause the script.
 *    click [count]        Left-click the middle of the screen (e.g. to get
 *                         through a conversation), 600ms apart.
 *    key <name>           Press a key (SDL key name, e.g. Escape).
 *    resize <w> <h>       Resize the game window for UI checks (640x480 minimum).
 *    mouseat <x> <y>      Move the mouse there (window pixels), e.g. to hover.
 *    talkto [npc#]        Talk to this NPC, or the nearest non-party person.
 *    join <npc#>          The NPC joins the party (1 Iolo, 2 Spark, 3 Shamino,
 *                         4 Dupre, 5 Jaana, 7 Sentri).
 *    bark <npc#> <text>   Float text over an NPC (0 the Avatar), as a
 *                         usecode bark would (voice clip by its hash).
 *    ucall <name>         Call a patch usecode function by name (the Avatar
 *                         as item, event party_idle): e.g. a skit function.
 *    partytalk [bored]    Run the patch usecode's party_idle function now
 *                         (the companions' idle talk, npctime.h), with the
 *                         idle event, or the bored one (standing still).
 *    pose <npc#>|nearest [frame]  Inspect a world actor (nearest: the nearest
 *                         not in the party, a monster); optionally set base
 *                         pose 0-15 (keeps the facing; 13 lies asleep), or a
 *                         whole frame 16-63 (16 faces south, 32 east, 48 west).
 *    tp <x> <y> [z]       Teleport the party to a tile.
 *    time <hour> [min]    Advance the clock to that time of day.
 *    light on|off         Turn the true-colour lighting on or off.
 *    view <n>             Lighting debug view: 0 normal, 2 height,
 *                         3 normals, 4 light only, 5 sun shadow,
 *                         6 contact shadow, 7 glow, 8 light 0, 9 material,
 *                         10 ambient occlusion, 11 fog kept off indoors
 *                         (green) or not (red), 12 caves: pools (blue),
 *                         wet rock (green), crystals (white), 13 a
 *                         gale's mist (blue), snow along the ground
 *                         (green), twirls (red), 14 walkways (green),
 *                         frozen puddles on them (blue, frost white),
 *                         15 Felucca's shadow by night, 16 the lie of the
 *                         land (terrain.h: tinted by height, a line every
 *                         lift), 17 how high surfaces are over the land
 *                         (green on it, red over it, blue under it).
 *    terrain [off|subtle|normal|bold]  Relief for the lighting (terrain.h):
 *                         the level; with no word, the level, tuning and cost.
 *    terrain <name> <v>   Tune it (hills, foothills, reach, clear, ramp,
 *                         lowlands, highlands, wavelength, shading, dunes,
 *                         dune_length; see Terrain::Params), and make the
 *                         land again.
 *    terrain raise on|off The land drawn raised too (stage 2, the default),
 *                         or only lit as raised (stage 1).
 *    terrain reload       Make the land again (after editing the map).
 *    terrain at [x y]     Heights at a tile corner (the Avatar's, if none).
 *    terrain check        Water level, steepest slope, highest point round
 *                         the view.
 *    terrain dump <file.pgm> [radius]  The heights round the Avatar (tiles
 *                         either side, default 128) as a greyscale picture.
 *    terrain kinds <file.pgm> [radius]  Likewise what each tile counts as
 *                         (1 water, 2 built, 4 mountain, added together).
 *    sea on|off|reset     The sea near the shore simulated (sea.glsl), or
 *                         the analytic surf; reset starts it afresh.
 *    sea debug <n>        Show the simulation: 0 off, 1 surface, 2 flow,
 *                         3 foam, 4 bed (water.frag sea_debug); 9 ships'
 *                         wakes (wake.frag: height grey, the wake blue, foam red).
 *    sea swell <a|auto>   Hold the swell's height (texels; ~0.25 calm).
 *    sea dump <file>      Write the simulation's textures (Light_frame::sea_dump).
 *    wake <h> [<l> [<v> [<a>]]]  Ships' wakes (wake.frag): their height (0 or 'off':
 *                         none), the length of the waves straight behind a ship
 *                         (texels) sailing at v (texels/s), the waves' dispersion
 *                         a (0.5 deep water, a narrow fan; 0.7 wider); prints the
 *                         newest point's speed.
 *    effects <bloom> <tilt-shift> <vignette>  Finishing effect strengths.
 *    ao <level>           Ambient occlusion: 0 off, 1 low, 2 normal, 3 strong.
 *    lut <name|path|none> [strength]  The look: a colour look-up table
 *                         (.cube) over the finished image, by its name in
 *                         <DATA>/luts or a file, and how much of it shows
 *                         (0-1).  'lut strength <0-1>' changes just that;
 *                         'lut list' prints the names.
 *    lampson              Light lamp posts and candles near the screen.
 *    effect <sprite> [dx dy [reps]]  Play an effect sprite near the Avatar.
 *    weather <rain|snow|blizzard|fog|lightning> [minutes]  Start weather.
 *    gale <0-1|auto>      Hold the wind (1 a gale: with snow, a blizzard).
 *    ice <0-1>            Puddles frozen over (holds the ground, as wetness).
 *    overcast <0-1|auto>  Hold the cloud cover (the sun dimmed, shadows soft).
 *    moons [<1-28>|auto]  Hold Trammel and Felucca as on that day of their
 *                         month (1: both new, 6: Trammel full, 7: both
 *                         gibbous, 8: Felucca full), or let them go; print
 *                         their phases, where they are and their light.
 *    flash <file.png>     Screenshot a lightning flash.
 *    avatar               Show the Avatar (hidden until the opening scene).
 *    respawn original|1|3|7|never|report  Remembered defeats (respawn.h): the
 *                         setting for this run, or print every egg record.
 *    eggs [radius]        Monster eggs near the Avatar (default 20 tiles) with
 *    eggs all [max]       their spawn, flags and record; 'all' loads the map.
 *    slay [radius] [max] [shape]  Kill the live monsters near the Avatar (not the party).
 *    tpe <x> <y> [z]      Teleport the party without skipping the eggs there.
 *    hatch <x> <y> [z] [must]  Hatch the egg at that tile (must: skip its chance roll).
 *    walkto <x> <y> [z]   The Avatar walks there (footsteps hatch eggs; tp doesn't).
 *    days <n>             The calendar moves on n days (the time of day stays).
 *    nap [dist]           The Avatar sleeps in the nearest bed or bedroll
 *                         (as a double-click: the hours asked, the time-lapse).
 *    saveload             Save the game and load it again in place.
 *    combat on|off        The party's combat mode (as the C key).
 *    tactical on|off      Tactical combat mode for this run (tactical.h).
 *    tactical pause|resume|slow|next  Pause (entering combat mode), resume,
 *                         toggle slow motion, select the next party member.
 *    tactical select <npc#>  Select a party member for orders.
 *    tactical trigger <name>|all on|off  Switch an auto-pause trigger.
 *    tactical order attack [npc#]|move <x y z>|hold|defend|retreat|clear
 *                         Give the selected member (else the Avatar) an order;
 *                         attack with no npc# picks the nearest enemy.
 *    tactical report      Print the mode, triggers, party, orders and enemies.
 *    place <shape> [frame [dx dy]]  Put an object on the ground by the Avatar.
 *    spawn <shape> [n]    Create temporary hostile monsters nearby.
 *    torch [brightness]   Make the Avatar carry a light (5 = a torch).
 *    cheats on|off        Exult's cheat keys (F2 cheat screen etc.; saved in the config).
 *    god on|off           The party comes to no harm (and is healed first).
 *    wizard on|off        Spells need no reagents or mana.
 *    spells               Every spell in the Avatar's spellbook (given one if need be).
 *    reagents [n]         n of each reagent into the Avatar's pack (99).
 *    npc <name>           List where townsfolk with that in their name are.
 *    dungeons [max]       List some places with dungeon (cave) areas.
 *    use <x> <y>          Double-click a spot in the window (screenshot
 *                         pixels): open a door, say.
 *    sail <dx> <dy>       The nearest ship sails that far (sail on|off: under way,
 *                         steered with the mouse without a deed, or stopped).
 *    pick <x> <y>         What's at a spot in the window (screenshot pixels),
 *                         and the lighting's surface data there.
 *    near [radius]        List the objects around the Avatar.
 *    over [x y]           List the objects whose boxes cover a tile (the
 *                         Avatar's) and the roof the game finds over it.
 *    find <shape> [max]   List where a shape is on the map, nearest first.
 *    shapes <text>        List shapes whose name contains the text.
 *    shapebmp <shape> <file.bmp> [sprites]  Save a shape's frames side by
 *                         side (from sprites.vga with 'sprites').
 *    spritecount          Print how many sprites (effects) there are.
 *    fps                  Print frames shown per second since the last fps.
 *    birds                List the birds and other creatures drawn now.
 *    fishjump             A fish jumps near the Avatar (if there's water).
 *    frogspots <r>        Banks frogs live on (by ponds, slow rivers) within r tiles.
 *    frogleap <tx> <ty>   The frog sitting nearest that tile leaps into the water
 *                         (frogs: 'birds' lists them, with where they're drawn).
 *    palette [first last] Print day palette entries.
 *    status               Print the time and the Avatar's position.
 *    lights               List the lights this frame: where on the screen,
 *                         how high, their reach and colour, and the box of
 *                         their own that their shadow rays pass through.
 *    shot <file.png>      Save a screenshot of the window.
 *    log <text>           Print text to stdout.
 *    quit                 Exit without saving.
 */
namespace Dev_script {
	bool active();    // Is a script set?
	void tick();      // Run due commands.  Called as frames are shown.
}    // namespace Dev_script

#endif
