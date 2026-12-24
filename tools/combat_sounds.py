#!/usr/bin/env python3
"""Refresh the shared combat layers in data/bgactions.flx.

Run from the source root with Python 3, numpy, scipy and ffmpeg with
libvorbis. All sources are Relit recordings in the existing action pack
and the three synthesized dragon jets. No game installation is read.
"""
from functools import lru_cache
from pathlib import Path
import struct
import subprocess

import numpy as np
from scipy import signal

RATE = 44100
PACK = Path("data/bgactions.flx")


def read_pack():
    data = PACK.read_bytes()
    count, = struct.unpack_from("<I", data, 84)
    objects = []
    for i in range(count):
        off, size = struct.unpack_from("<II", data, 128 + i * 8)
        objects.append(data[off:off + size])
    header, *lines = objects[0].decode().splitlines()
    assert header == "BG-ACTIONS-1"
    return data[:128], objects, {k: int(v) for k, v in (line.split() for line in lines)}


def write_pack(header, objects, routes):
    objects[0] = ("BG-ACTIONS-1\n" + "".join(f"{k} {v}\n" for k, v in routes.items())).encode()
    out = bytearray(header)
    struct.pack_into("<I", out, 84, len(objects))
    off = 128 + 8 * len(objects)
    for obj in objects:
        out.extend(struct.pack("<II", off, len(obj)))
        off += len(obj)
    tmp = PACK.with_suffix(".tmp")
    tmp.write_bytes(out + b"".join(objects))
    tmp.replace(PACK)


def transcode(data, *args):
    return subprocess.run(["ffmpeg", "-v", "error", *args, "pipe:1"],
                          input=data, capture_output=True, check=True).stdout


def unit(x):
    return x / max(np.abs(x).max(), 1.e-8)


def encode(x, peak):
    x = signal.sosfilt(signal.butter(2, 55, "highpass", fs=RATE, output="sos"), x)
    x[:32] *= np.linspace(0, 1, 32)
    x[-1100:] *= np.linspace(1, 0, 1100)
    pcm = (unit(np.tanh(unit(x) * 1.35)) * peak).astype("<f4")
    return transcode(pcm.tobytes(), "-ar", str(RATE), "-ac", "1", "-f", "f32le", "-i", "-",
                     "-c:a", "libvorbis", "-q:a", "6", "-fflags", "+bitexact", "-f", "ogg")


def build():
    header, objects, routes = read_pack()
    rng = np.random.default_rng(8143)

    def bind(route, takes):
        for i, index in enumerate(takes):
            routes[route + (f"/{i}" if i else "")] = index

    def takes(route):
        return [routes[route + suffix] for suffix in ("", "/1", "/2")]

    @lru_cache(None)
    def source(name):
        data = Path(name).read_bytes() if name.endswith(".ogg") else objects[routes[name]]
        raw = transcode(data, "-i", "-", "-ar", str(RATE), "-ac", "1", "-f", "f32le")
        return unit(np.frombuffer(raw, "<f4"))

    def layer(name, speed=1, delay=0, trim=0):
        x = source(name)
        return np.interp(((t - delay) * speed + trim) * RATE, np.arange(len(x)), x, left=0, right=0)

    def noise(low, high):
        filt = signal.butter(2, [low, high], "bandpass", fs=RATE, output="sos")
        return unit(signal.sosfilt(filt, rng.normal(size=len(t))))

    def pulse(start, decay, rise=.001):
        u = np.maximum(0, t - start)
        return (1 - np.exp(-u / rise)) * np.exp(-u / decay)

    def render(key, x, peak):
        # Private source keys keep regeneration independent of sample numbering.
        if key not in routes:
            routes[key] = len(objects)
            objects.append(None)
        index = routes[key]
        objects[index] = encode(x, peak)
        return index

    new, bows, bolts, arrows, ice, bone = [], [], [], [], [], []
    for i, speed in enumerate((1.04, .91, 1.13)):
        t = np.arange(round(.25 * RATE)) / RATE
        # A second mechanical stop, a wooden body and a short string release.
        click = layer("shoot-triple-crossbow", speed, trim=(.024, .128, .289)[i])
        click *= np.clip((.09 - t) / .025, 0, 1)
        wood = noise(160, 560) * pulse(.004, .028)
        string = layer("shoot-bow", 1.05 / speed, (.036, .018, .046)[i])
        new.append(render(f"layer/latch/{i}", click + .68 * wood + .42 * string, .51))
        # Bowstring tension falls away after release. Keep this softer
        # and longer than the short wooden crossbow latch.
        phase = 2 * np.pi * 228 * speed * (t + .006 * (1 - np.exp(-t / .022)))
        twang = sum(np.sin(phase * h) / np.sqrt(h) for h in (1, 2.01, 3.04, 5.13))
        bow = (.68 * layer("shoot-bow", speed) + .36 * wood + .135 * twang * pulse(.004, .048)
               + .88 * noise(940, 5100) * pulse(.012, .052, .009))
        bows.append(render(f"layer/bow/{i}", bow, .39))
        # Keep the contact at the front of the take, including bolt impacts.
        bolt = layer("ranged-crossbow-hit", speed, trim=.048)
        thud = noise(105, 350) * pulse(.008, .034)
        bolts.append(render(f"layer/bolt/{i}", bolt + .74 * thud, .54))
        arrow = layer("ranged-bow-hit", speed)
        arrows.append(render(f"layer/arrow/{i}", arrow + .56 * thud, .50))

        t = np.arange(round((.77 + .05 * i) * RATE)) / RATE
        jet = layer(f"data/relit_sounds/dragon_jet_{i}.ogg", 1.16)
        frost = noise(1300, 5200) * pulse(.01, .20, .022)
        growl = layer("attack-as-dragon", speed * .78)
        breath = .60 * jet + .60 * growl + .44 * frost + .30 * layer("ranged-dragon-breath-hit", speed)
        ice.append(render(f"layer/frost/{i}", breath, .44))
        rattle = layer("attack-as-skeleton", speed * .74, .005)
        rasp = layer("attack-as-drake", speed * .79, .015)
        bone.append(render(f"layer/rasp/{i}", .47 * jet + .68 * rattle + .60 * rasp + .22 * growl, .43))

    # The hatchlings often rush together. Short calls leave space for
    # their own contact sounds and the adult dragon behind them.
    small, jaws = [], []
    for i, speed in enumerate((1.22, 1.04, 1.36)):
        t = np.arange(round(.38 * RATE)) / RATE
        hiss = layer("attack-as-drake", speed, trim=(.04, .16, .08)[i])
        snort = layer("attack-as-dragon", speed * 1.52)
        air = noise(550, 2100) * pulse(.018, .10, .016)
        fade = np.clip((.38 - t) / .12, 0, 1)
        small.append(render(f"layer/hatchling/{i}", (hiss * .43 + snort * .61 + air * .33) * fade, .245))
        snap = layer("attack-as-skeleton", speed * .74, .005)
        jaws.append(render(f"layer/jaws/{i}", (snap * .73 + snort * .37 + air * .38) * fade, .35))

    original = takes("shoot-crossbow")
    crossbow = [v for pair in zip(original, new) for v in pair]
    bind("weapon/598/0", crossbow)
    bind("missile-impact/598", bolts)

    # SI IDs below are weapon shape / original digital sound slot. Only
    # source-specific routes may replace the shared lightning spell.
    bind("si/breath/877/877/67", ice)
    bind("si/breath/460/731/67", bone)
    bind("si/weapon/598/12", crossbow)
    bind("si/missile-impact/598", bolts)
    for weapon in (597, 606):
        bind(f"si/weapon/{weapon}/12", bows)
        bind(f"si/missile-impact/{weapon}", arrows)
    bind("si/armor-deflect", takes("armor-deflect"))
    for weapon in (0, -1):
        bind(f"si/melee-impact/{weapon}", takes("melee-impact/0"))

    steel = {9: [564, 567, 578, 589, 594, 599, 601, 608, 620, 636, 698],
             11: [231, 535, 552, 602, 603, 618, 637, 710], 12: [592]}
    blunt = {9: [241, 520, 595, 596, 624, 625, 640, 659, 926],
             11: [508, 590, 600, 701], 61: [623, 942], 125: [557]}
    for weapons, swing, hit in ((steel, "swing-sword", 599), (blunt, "swing-club", 590)):
        for slot, shapes in weapons.items():
            for shape in shapes:
                bind(f"si/weapon/{shape}/{slot}", takes(swing))
                bind(f"si/melee-impact/{shape}", takes(f"melee-impact/{hit}"))
                bind(f"si/melee-impact/{shape}/target/528", takes("melee-impact/599/target/528"))

    bind("si/weapon/563/7", [routes["shoot-blowgun"]])
    bind("si/missile-impact/563", [routes["ranged-blowgun-hit"]])
    bind("si/weapon/622/125", [routes["swing-whip"]])
    bind("si/melee-impact/622", takes("melee-impact/0"))
    bind("si/monster/528/0", [routes["attack-as-skeleton"]])
    bind("si/monster/447/9", takes("wolf-attack-fallback"))
    bind("si/monster/798/53", small)
    bind("si/weapon/460/61", jaws)

    # The cyclops uses the same broad arm swing with its fists
    # and its usual club. Leave the last part of the call open for the hit.
    calls, palms, clubs, misses = [], [], [], []
    for i, speed in enumerate((.92, 1.06, .83, .98)):
        t = np.arange(round(.74 * RATE)) / RATE
        throat = layer("troll-attack-fallback", speed, trim=(.045, .087, .016, .06)[i])
        chest = layer("cyclops-attack-fallback", speed * .91, delay=(.024, .012, .008, .048)[i])
        rasp = layer("alligator-attack-fallback", (1.24, 1.65, 1.02, 1.32)[i], trim=.075)
        snarl = layer("attack-as-dragon", speed, delay=(0, .055, .09, 0)[i])
        # Alternate a short bark with a longer rising bellow. Use the same
        # low voice underneath so the calls still belong to one creature.
        voice = ((.85, 1., .48, .82)[i] * throat + .60 * chest
                 + (.6, .13, .72, .24)[i] * rasp + (.0, .46, .22, .82)[i] * snarl)
        edge = signal.butter(2, [420, 2300], "bandpass", fs=RATE, output="sos")
        voice += .46 * unit(signal.sosfilt(edge, voice))
        pitch = (.15, .41, -.22, .26)[i]
        voice = np.interp(t + pitch * t * (.53 - t), t, voice)
        voice *= np.clip(((.70, .53, .74, .6)[i] - t) / .24, 0, 1)
        air = layer("swing-club", .86 * speed, .31)
        calls.append(render(f"layer/cyclops-call/{i}", voice + .22 * air, .31))

        # Stagger the heels of the palms and fingers by milliseconds.
        # Short reflections give the crack width without a metallic ring.
        t = np.arange(round(.44 * RATE)) / RATE
        clap = np.zeros_like(t)
        for start, weight in ((.001, .73), (.006, 1.), (.014, .83), (.021, .55)):
            tap = pulse(start * speed, .006, .00035)
            clap += weight * tap * (noise(580, 2400) + .76 * noise(1700, 8300))
        clap += .58 * noise(390, 3200) * pulse(.018, .068)
        clap = unit(clap)
        clap += .27 * np.roll(clap, round(.042 * speed * RATE))
        misses.append(clap)
        body = noise(95, 360) * pulse(.005, .065)
        bass = np.sin(2 * np.pi * 88 * speed * (t + .016 * (1 - np.exp(-t / .012))))
        body = unit(body + .26 * bass * pulse(.006, .078, .006))
        palm = layer(("melee-impact/0", "melee-impact/0/1", "melee-impact/0/2", "melee-impact/0")[i], .85 * speed)
        club = layer("melee-impact/590", .91 * speed)
        palms.append(render(f"layer/cyclops-palm/{i}", clap + .59 * body + .53 * palm, .58))
        clubs.append(render(f"layer/cyclops-club/{i}", .78 * clap + .51 * body + .78 * club, .54))

    # Shape 501 is the monster cyclops in both campaigns. A dodge
    # leaves just the sound of the hands closing, without a body hit.
    for prefix in ("", "si/"):
        for weapon, hits in ((0, palms), (590, clubs)):
            bind(f"{prefix}melee-call/501/{weapon}", calls)
            bind(f"{prefix}melee-impact/{weapon}/source/501", hits)
            bind(f"{prefix}armor-deflect/{weapon}/source/501", hits)
    air_claps = [render(f"layer/cyclops-air/{i}", x, .30) for i, x in enumerate(misses)]
    bind("melee-miss/501/0", air_claps)
    bind("si/melee-miss/501/0", air_claps)

    # Physical weight is a quiet, independent layer, only on heavy hits.
    # A pitch drop gives the initial pressure wave a short, pitched body.
    def drop(hz, extra, decay):
        return np.sin(2 * np.pi * (hz * t + extra * decay * (1 - np.exp(-t / decay))))

    def shared(key, x, peak):
        index = render(f"layer/{key}/{i}", x, peak)
        for prefix in ("", "si/"):
            routes[prefix + key + (f"/{i}" if i else "")] = index

    for i, speed in enumerate((1., .89, 1.13)):
        t = np.arange(round(.57 * RATE)) / RATE
        weight = (.48 * drop(77 * speed, 120, .018) * pulse(.003, .064, .003)
                  + 1.1 * noise(82, 360) * pulse(.003, .068)
                  + .41 * noise(370, 1240) * pulse(.02, .087))
        shared("weight/body", weight, .36)
        snap = layer("melee-impact/599/target/528", .77 * speed)
        shared("weight/bone", weight + .47 * snap * pulse(.002, .094), .33)
        # Approaching giants press into the ground, then scuff it.
        ground = noise(125, 365) * pulse(.019, .064)
        tread = .78 * weight + .93 * ground + .24 * noise(430, 1800) * pulse(.049, .095, .014)
        shared("presence/tread", tread, .34)
        rattle = sum(noise(680, 3800) * pulse(s * speed, .012) for s in (.011, .035, .098, .158))
        shared("presence/bones", .45 * snap + .56 * rattle, .28)
        t = np.arange(round(.88 * RATE)) / RATE
        chest = layer("attack-as-dragon", speed * .62, trim=.075)
        air = noise(120, 720) + .25 * noise(900, 2200)
        shared("presence/wing", (air + .48 * chest) * pulse(0, .195, .085), .28)
        shared("presence/breath", (air + .76 * layer("cyclops-attack-fallback", speed * .63))
               * pulse(.01, .22, .074), .22)

        # The release is short and airy. Reserve the low end and the
        # brightest transient for collision, even for point-blank shots.
        wind = noise(220, 1600)
        hiss = noise(1600, 6200)
        whoosh = (wind + .31 * hiss) * pulse(0, .089, .009)
        rush = drop(510 * speed, -337 * speed, .066) * pulse(0, .105, .011)
        shimmer = drop(768 * speed, -405 * speed, .092) * pulse(.009, .126, .025)
        embers = noise(140, 740) * pulse(.042, .177, .022)
        crack = hiss * pulse(.001, .019, .0005)
        boom = (noise(72, 275) + .22 * drop(91 * speed, 135, .036)) * pulse(.001, .119)
        flare = noise(360, 2300) * pulse(.002, .095) + .31 * crack
        sparks = sum(noise(1200, 6200) * pulse(s * speed, .007) for s in (.012, .038, .068, .124, .217))
        frost = sum(np.sin(2 * np.pi * hz * speed * t) * pulse(s, .064)
                    for hz, s in ((1290, .001), (1930, .017), (1620, .062), (2420, .095)))
        for prefix, cold in (("", False), ("si/", True)):
            def spell(key, x, peak):
                route = prefix + key + (f"/{i}" if i else "")
                routes[route] = render(f"layer/{prefix}{key}/{i}", x, peak)
            spell("spell-launch/856", whoosh + .28 * rush + .115 * shimmer +
                  (.052 * frost if cold else .16 * sparks), .31)
            blast = boom + .45 * flare + (.11 * frost + .23 * crack + .10 * shimmer
                                          if cold else .32 * sparks + .75 * embers)
            spell("spell-impact/856", blast, .49)
            # Mind Blast rises in beating fifths, Death Bolt falls
            # through a hollow, breathy octave. Leave the low boom to fire.
            if cold:
                voice = drop(378 * speed, -205, .118) + .42 * drop(569 * speed, -310, .118)
            else:
                voice = drop(82 * speed, 180, .094) + .41 * drop(164 * speed, 357, .093)
            halo = voice * (1 + .43 * np.cos(2 * np.pi * 16 * t)) * pulse(.001, .191, .013)
            spell("spell-launch/527", .72 * whoosh + .29 * halo, .29)
            spell("spell-impact/527", .34 * boom + .34 * flare + .29 * halo + .66 * embers, .43)
        # Multiple short arcs precede a rolling, lower thunder tail.
        arcs = (.57 * np.roll(crack, int(.023 * speed * RATE))
                + .43 * np.roll(crack, int(.058 * speed * RATE)))
        shared("spell-launch/807", .26 * whoosh + .49 * crack + .55 * sparks + arcs, .31)
        thunder = (.70 * boom + .94 * crack + .59 * arcs + .36 * sparks
                   + .92 * noise(80, 650) * pulse(.047, .245, .025))
        shared("spell-impact/807", thunder, .51)
        steel = layer("melee-impact/599", speed)
        shared("spell-impact/287", .69 * steel + .37 * flare + .67 * boom + .071 * frost, .52)

    t = np.arange(round(.44 * RATE)) / RATE
    beats = np.zeros_like(t)
    for start, freq, level in ((.002, 72, 1.), (.156, 94, .64)):
        beats += level * (drop(freq, 33, .035) + .76 * noise(75, 207)) * pulse(start, .041, .012)
    shared_beat = render("layer/pulse", beats, .33)
    for prefix in ("", "si/"):
        routes[prefix + "heartbeat"] = shared_beat
    write_pack(header, objects, routes)


if __name__ == "__main__":
    build()
