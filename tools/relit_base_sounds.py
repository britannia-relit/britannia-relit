#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build standalone Relit effects from the repository root, after combat_sounds.py.

No original game or Sound Studio installation is required. The native SI action
archive stays editable in Sound Studio. Its specific cues override these generic
slot sounds in the engine. Use --report PATH to export the SI fallback sources.
"""
import argparse
import csv
from pathlib import Path
import re
import struct

import numpy as np
from scipy import signal

from combat_sounds import RATE, encode, read_pack, transcode, unit, write_pack


def unpack(name):
    data = Path("data", name + ".flx").read_bytes()
    count, = struct.unpack_from("<I", data, 84)
    return [data[o:o+n] for o, n in struct.iter_unpack("<II", data[128:128+8*count])]


def save(name, title, samples):
    pos = 128 + len(samples) * 8
    out = bytearray(struct.pack("<80sIII36x", title, 0xffff1a00, len(samples), 0xcc))
    for sample in samples:
        assert sample.startswith(b"OggS")
        out.extend(struct.pack("<II", pos, len(sample)))
        pos += len(sample)
    path = Path("data", name + ".flx")
    tmp = path.with_suffix(".tmp")
    tmp.write_bytes(out + b"".join(samples))
    tmp.replace(path)


# Events with no shared entry in audio/conv.cc. Several source objects share
# one SI slot. Choose a general fallback and keep the object-specific routes.
NATIVE = {
    0: "usecode/286/122", 8: "weapon/857/8", 14: "usecode/839/14",
    25: "usecode/664/25", 27: "usecode/988/27", 29: "usecode/800/29",
    53: "monster/798/53", 58: "weapon/337/58", 60: "usecode/286/60",
    69: "weapon/281/69", 77: "monster/495/77", 81: "usecode/839/81",
    85: "usecode/693/85", 97: "weapon/530/97", 104: "usecode/800/104",
    105: "usecode/225/105", 106: "usecode/225/106",
    119: "usecode/929/119", 122: "usecode/286/122",
}


def build(report):
    bg = unpack("relitsfx")
    si = unpack("siactions")
    keys = {k: int(v) for k, v in (line.split() for line in si[0].decode().splitlines()[1:])}
    header, samples, routes = read_pack()
    rng = np.random.default_rng(55091)

    def time(seconds):
        return np.arange(round(seconds * RATE)) / RATE

    def noise(lo, hi):
        filt = signal.butter(2, (lo, hi), btype="bandpass", fs=RATE, output="sos")
        return unit(signal.sosfilt(filt, rng.normal(size=len(t))))

    def tone(hz, end=None):
        return signal.chirp(t, hz, t[-1], end if end is not None else hz, method="logarithmic")

    def pulse(start, decay, rise=.002):
        u = np.maximum(0, t - start)
        return (1 - np.exp(-u / rise)) * np.exp(-u / decay)

    def crackle(rate):
        clicks = np.zeros_like(t)
        for start in rng.uniform(.002, t[-1], int(t[-1] * rate)):
            i = int(start * RATE)
            length = min(len(t) - i, round(.034 * RATE))
            clicks[i:i+length] += rng.normal(size=length) * np.exp(-t[:length] / .006)
        return unit(clicks)

    # Short, low-level variants for the three fire animation slots.
    for i in range(3):
        t = time(.66 + i * .12)
        flame = noise(95, 490) * (.54 + .23 * tone(4+i)) + .29 * noise(800, 3600)
        bg[20+i] = encode(flame + .73 * crackle(14+i*4), .21)

    # Design the remaining SI-only cues. 135 was a generic conversion
    # marker. Give a raw request a restrained transient instead of a beep.
    extra = {}

    def add(slot, name, x, peak=.34):
        extra[slot] = (name, encode(x, peak))

    t = time(.96)
    for slot, high in ((3, 840), (120, 470)):
        u = t / t[-1]
        suction = (.85 * noise(190, 1600) + .09 * tone(122, high)) * u**2
        add(slot, "trap suction", suction * np.clip((.78-t)*35, 0, 1)
            + .62 * noise(80, 450) * pulse(.778, .046))
    for slot, hz in ((4, 192), (123, 257)):
        horn = sum(tone(hz*n*.93, hz*n) / n for n in range(1, 7))
        add(slot, "horn", (horn + .4 * noise(220, 900)) * pulse(0, .60, .064)
            * (1 + .055 * tone(5)) * np.clip((.95-t)*7, 0, 1))
    add(6, "stone door", noise(105, 530)*pulse(0, .36, .053)
        + (noise(75, 280) + .23 * tone(87, 67))*pulse(.57, .091))
    add(19, "steam hiss", noise(1450, 7700) * pulse(0, .31, .035), .24)
    add(23, "fire rush", (noise(64, 650) + .32 * crackle(35)) * pulse(0, .29, .017))
    add(24, "conveyor", noise(105, 1800) * sum(pulse(x, .033) for x in np.arange(0, .9, .145))
        + .07 * tone(118) * pulse(0, .55), .22)
    # Keep the natural pitch bends of the cat and the first call above
    # Fawn's docks. Trim the surrounding water and leave a short air tail.
    def call(key, start, duration, speed, low):
        pcm = transcode(si[keys[key]], "-i", "-", "-ss", str(start), "-t", str(duration),
                        "-ar", str(RATE), "-ac", "1", "-f", "f32le")
        take = np.frombuffer(pcm, "<f4")
        assert len(take) > RATE * .3, key
        y = np.interp(t * RATE * speed, np.arange(len(take)), take, right=0)
        y = signal.sosfilt(signal.butter(3, low, "highpass", fs=RATE, output="sos"), y)
        return unit(y) * np.minimum(1, t/.016) * np.clip((len(take)/(RATE*speed) - t)/.07, 0, 1)

    cat = call("monster/495/77", 0, .46, .83, 200)
    add(51, "cat call", cat + .08 * noise(380, 1690) * pulse(0, .245, .077), .20)
    gull = call("fawn_day", .33, 1.06, 1.14, 680)
    add(76, "gulls", gull + .14 * noise(830, 2300) * pulse(0, .36, .12), .18)
    add(98, "footfall", noise(90, 490) * pulse(0, .060)
        + .47 * noise(480, 2700) * pulse(.025, .053), .25)
    add(102, "energy bolt", (tone(1680, 62) + .89 * noise(200, 3200)) * pulse(0, .102))
    add(135, "soft contact", (noise(140, 710) + .25 * tone(116, 75))*pulse(0, .045), .18)
    t = time(2.4)
    add(13, "ghost wind", (noise(180, 640) + .18*tone(271, 434)
        + .15*tone(273, 438)) * pulse(0, .65, .21), .21)
    add(63, "deep crackle", noise(62, 210) + .5*crackle(17), .21)
    add(87, "sizzle", noise(1050, 4900)*.62 + crackle(41), .18)

    slots = [None] * 136
    origin = [None] * len(slots)
    table = Path("audio/conv.cc").read_text().split("const int bgconv[] = {")[1].split("};")[0]
    mapping = [int(n) for n in re.findall(r"^\s*(-?\d+)", table, re.MULTILINE)]
    assert len(mapping) == len(bg) == 117
    for i, slot in enumerate(mapping):
        if 0 <= slot < 135 and slots[slot] is None:
            slots[slot], origin[slot] = bg[i], f"relitsfx/{i}"
    for slot, key in NATIVE.items():
        slots[slot], origin[slot] = si[keys[key]], "siactions/" + key
    for slot, (name, clip) in extra.items():
        slots[slot], origin[slot] = clip, "synth/" + name
    origin[51] = "layer/monster/495/77"
    origin[76] = "layer/fawn_day"
    assert all(slots), [i for i, clip in enumerate(slots) if not clip]

    # Intro cues bypass the numbered world effects. Synthesize at the
    # length of each shot so the original cinematic timing is unchanged.
    def intro(key, x, peak=.32):
        key = "intro/" + key
        if key not in routes:
            routes[key] = len(samples)
            samples.append(None)
        samples[routes[key]] = encode(x, peak)

    for i, length in enumerate([1.087, .48, .226, 1., 1.065]):
        t = time(length)
        key = f"static{i+1}" if i < 3 else ("outstatic" if i == 3 else "outnoise")
        intro(key, noise(290, 7400)*(.62 + .18*tone(51, 74)) + .25*crackle(36), .17)
    for i, length in enumerate([1.171, 1.356, 1.549, 1.185]):
        t = time(length)
        surge = tone(134+i*13, 61) + .39*tone(273+i*26, 121) + 1.23*noise(94, 770)
        intro(f"guardian{i+1}", surge * pulse(0, .37, .019) + .51*noise(470, 3700)*pulse(0, .06))
    t = time(.52)
    intro("monitorslap", noise(119, 860)*pulse(0, .044)+.64*noise(1200, 6500)*pulse(.005, .017))
    t = time(14.584)
    portal = .51 * noise(98, 750) + .14 * (tone(185, 218) + tone(186, 220) + .43*tone(277, 327))
    intro("moongate", portal*(.76+.18*tone(.44))*np.minimum(1, t*3)*np.clip((t[-1]-t)*1.3, 0, 1), .19)
    t = time(1.595)
    intro("shot", noise(73, 382)*pulse(.005, .28) + noise(420, 5100)*pulse(0, .06)
          + .28*tone(113, 42)*pulse(.009, .18), .52)
    save("relitsfx", b"Britannia Relit - Black Gate", bg)
    save("relitsfxsi", b"Britannia Relit - Serpent Isle", slots)
    write_pack(header, samples, routes)
    if report:
        with open(report, "w", newline="") as out:
            csv.writer(out).writerows([("SI slot", "Source"), *enumerate(origin)])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--report")
    build(parser.parse_args().report)
