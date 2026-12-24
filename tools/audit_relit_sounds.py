#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Validate Relit packs and loose clips with numpy and soundfile.

Use --studio ../sound-studio for an additional coverage check of the two
authoring catalogues. A numbered fallback is a valid assignment, even when
there is no per-object recording. Use sfx_audit for actual engine playback.
"""
import argparse
import csv
import io
from pathlib import Path
import re
import struct
import sys

import numpy as np
import soundfile as sf


def entries(path):
    blob = path.read_bytes()
    magic, count, version = struct.unpack_from('<III', blob, 80)
    if (magic, version) != (0xffff1a00, 0xcc) or not 1 <= count <= 65536:
        raise ValueError(f'{path}: invalid FLEX header')
    end = 128 + 8 * count
    for i in range(count):
        off, size = struct.unpack_from('<II', blob, 128 + 8*i)
        if off < end or not size or off + size > len(blob):
            raise ValueError(f'{path}: invalid entry {i}')
        yield blob[off:off+size]


def actions(data, game, clips):
    name = game + 'actions'
    index, *samples = entries(data / (name + '.flx'))
    version, *lines = index.decode('ascii').splitlines()
    if version != game.upper() + '-ACTIONS-1':
        raise ValueError(f'{name}: wrong index version')
    routes = {}
    if not lines:
        raise ValueError(f'{name}: empty action index')
    for line in lines:
        key, value = line.split()
        if not 1 <= int(value) <= len(samples) or key in routes:
            raise ValueError(f'{name}: invalid route {line}')
        routes[key] = f'{name}/{value}'
    clips.update((f'{name}/{i}', sample) for i, sample in enumerate(samples, 1))
    return routes


def catalogue(studio, game, routes, clips):
    sys.path.insert(0, str(studio / 'tools'))
    from bg_defaults import routes as contexts
    with (studio / 'data' / (game + '_actions.csv')).open() as stream:
        for row in csv.DictReader(stream):
            slot = row['sfx']
            try:
                keys = contexts(row) if game == 'bg' else [row['route']]
            except ValueError:
                keys = [row['id']]
            for key in keys:
                choices = [key]
                if key.startswith('hit/'):
                    weapon = key.split('/')[1]
                    choices += [kind + '/' + weapon for kind in ('melee-impact', 'missile-impact')]
                sample = next((routes[k] for k in choices if k in routes), None)
                if not sample and slot.isdecimal():
                    sample = ('relitsfx/' if game == 'bg' else 'relitsfxsi/') + slot
                elif not sample:
                    aliases = {'snow_air': 'ambient/snow', 'cave_air': 'ambient/dungeon'}
                    names = [slot + '_0', aliases.get(slot, slot)]
                    if slot.startswith('step_'):
                        names.insert(0, 'bg_' + slot + '_0')
                    sample = next((n + '.ogg' for n in names if n + '.ogg' in clips), None)
                yield game, row['id'], key, sample


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=Path('data'))
    parser.add_argument('--studio', type=Path)
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    clips = {}
    assignments = []
    for name, count, game in [('relitsfx', 117, 'bg'), ('relitsfxsi', 136, 'si')]:
        samples = list(entries(args.data / (name + '.flx')))
        if len(samples) != count:
            raise ValueError(f'{name}: expected {count} slots, got {len(samples)}')
        for i, sample in enumerate(samples):
            key = f'{name}/{i}'
            clips[key] = sample
            assignments.append((game, 'base', str(i), key))
    shared = actions(args.data, 'bg', clips)
    bg = {k: v for k, v in shared.items() if not k.startswith('si/')}
    si = actions(args.data, 'si', clips)
    si.update((k[3:], v) for k, v in shared.items() if k.startswith('si/'))
    folder = args.data / 'relit_sounds'
    for path in sorted(folder.rglob('*.ogg')):
        key = path.relative_to(folder).as_posix()
        clips[key] = path.read_bytes()
        assignments.append(('both', 'loose', key, key))
    # The source installation list also describes what must be in a staged package.
    manifest = Path(__file__).resolve().parents[1] / 'data' / 'Makefile.am'
    required = set(re.findall(r'relit_sounds/([a-z0-9_/]+\.ogg)', manifest.read_text()))
    actual = {k for k in clips if k.endswith('.ogg')}
    if not required or not actual:
        raise ValueError('Missing relit_sounds directory or installation list')
    for key in sorted(required - actual):
        assignments.append(('both', 'missing loose', key, key))
    for key in sorted(actual - required):
        assignments.append(('both', 'not packaged', key, None))
    for game, routes in [('bg', bg), ('si', si)]:
        assignments.extend((game, 'action', k, v) for k, v in sorted(routes.items()))
        print(game, len(routes), 'effective action keys')
        if args.studio:
            rows = list(catalogue(args.studio, game, routes, clips))
            assignments.extend(rows)
            print(game, len({r[1] for r in rows}), 'catalogue entries,', len(rows), 'contexts')
    peaks = {}
    failed = 0
    for key, blob in clips.items():
        try:
            with sf.SoundFile(io.BytesIO(blob)) as sound:
                x = sound.read(dtype='float32')
                if not len(x) or len(x) != sound.frames or not np.isfinite(x).all():
                    raise ValueError('incomplete or non-finite audio')
                peak = float(np.abs(x).max())
                if peak < .002:
                    raise ValueError('silent or below -54 dBFS peak')
                peaks[key] = round(20*np.log10(peak), 2)
        except (ValueError, RuntimeError) as error:
            print(key, error)
            failed += 1
    for row in assignments:
        if row[-1] not in clips:
            print('Unresolved', *row)
            failed += 1
    if args.report:
        with args.report.open('w', newline='') as stream:
            out = csv.writer(stream)
            out.writerow(['game', 'assignment', 'context', 'recording', 'peak dBFS'])
            for row in assignments:
                out.writerow([*row, peaks.get(row[-1], 'FAILED')])
    print(len(clips), 'recordings checked,', failed, 'errors')
    return int(bool(failed))


if __name__ == '__main__':
    sys.exit(main())
