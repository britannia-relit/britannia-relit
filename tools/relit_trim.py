"""Optional carpet trim for private world projects."""

import re
import struct
from pathlib import Path


def install_tassels(staged, config, archive=None):
    """Add six hand-drawn 8x8 end tiles in unused frames 26–31 of carpet 47."""
    # The paired knots match the gold and blue threads of the installed carpet.
    palette = dict(zip(".+o=*ab", (0, 6, 8, 10, 136, 84, 85)))
    caps = [
        [
            "..*...*.",
            ".*o.+.o.",
            ".o+.o.+.",
            ".+o=+o=+",
            ".o=oo=oo",
            ".+oba=ba",
            ".=o=o+o+",
            ".oo+a=b=",
        ],
        [
            "..*...*.",
            "+.o.+.o.",
            "o.+.o.+.",
            "=+o=+o=+",
            "oo=oo=oo",
            "ababbaba",
            "o+o+o+o+",
            "babababa",
        ],
        [
            "..*...*.",
            "+.o.+.o.",
            "o.+.o.+.",
            "=+o=+o=.",
            "oo=oo=o.",
            "ababoo+.",
            "o+o+=o=.",
            "=ba=oo+.",
        ],
    ]
    ends = caps + [list(reversed(rows)) for rows in caps]
    fringe = bytes(palette[c] for piece in ends for row in piece for c in row)
    offset = 128 + 47 * 8
    archive = archive or staged / "mods/Ultima6v1.3/patch/shapes.vga"
    if not archive.is_file() or archive.is_symlink():
        return False
    data = bytearray(archive.read_bytes())
    pos, length = struct.unpack_from("<II", data, offset)
    if length:
        # Never replace custom artwork or append twice when resuming an export.
        return length == 2048 and data[pos + 26 * 64 : pos + length] == fringe
    match = re.search(r"<blackgate>.*?<path>([^<]+)</path>", config, re.S)
    if not match:
        return False
    source = Path(match.group(1).strip()) / "STATIC/SHAPES.VGA"
    if not source.is_file():
        return False
    with source.open("rb") as stream:
        stream.seek(offset)
        start, size = struct.unpack("<II", stream.read(8))
        if size != 26 * 64:
            return False
        stream.seek(start)
        tiles = stream.read(size)
        if len(tiles) != size:
            return False
    struct.pack_into("<II", data, offset, len(data), size + len(fringe))
    data.extend(tiles + fringe)
    archive.write_bytes(data)
    return True


def install_dyes(staged, config, archive=None):
    """Make fitted sets in the private patch using the campaign's own palette.

    Flats have 32 frame slots. Shapes 52–63 have 16 plain, passable frames.
    Preserve those verbatim and use slots 16–24 only in a compatible patch.
    The slot mapping is stable across launches and portable .world files.
    """
    archive = archive or staged / "mods/Ultima6v1.3/patch/shapes.vga"
    match = re.search(r"<blackgate>.*?<path>([^<]+)</path>", config, re.S)
    if not match or not archive.is_file() or archive.is_symlink():
        return False
    source = Path(match.group(1).strip()) / "STATIC/SHAPES.VGA"
    if not source.is_file():
        return False
    base = source.read_bytes()
    patch = bytearray(archive.read_bytes())

    def shape(data, number):
        pos, size = struct.unpack_from("<II", data, 128 + number * 8)
        return bytes(data[pos : pos + size])

    # In order of increasing darkness. Keep metallic trim and edge shadows.
    dyes = (
        (22, 23, 24, 25, 26, 27),  # crimson
        (166, 167, 168, 169, 170, 171),  # sage
        (89, 90, 91, 92, 93, 94),  # plum
        (118, 119, 120, 121, 122, 123),  # pearl
        (179, 180, 181, 182, 183, 184),  # terracotta
        (125, 126, 127, 128, 129, 130),  # charcoal
    )
    patterns = (
        (47, (26, 27, 28, 3, 0, 1, 29, 30, 31), (83, 84, 85, 86)),
        (27, (0, 1, 2, 3, 14, 4, 5, 6, 7), (81, 82, 83)),
    )
    changed = False
    for family, (number, frames, yarn) in enumerate(patterns):
        src = shape(patch, number) or shape(base, number)
        if len(src) != (32 if family == 0 else 30) * 64:
            return False
        tiles = b"".join(src[i * 64 : (i + 1) * 64] for i in frames)
        for index, ramp in enumerate(dyes):
            slot = 52 + family * len(dyes) + index
            original = shape(base, slot)
            if len(original) != 16 * 64:
                return False
            shades = ramp[2:] if family == 0 else ramp[:3]
            dyed = bytearray(
                tiles.translate(bytes.maketrans(bytes(yarn), bytes(shades)))
            )
            if family == 1:
                # A repeating lozenge stitched into the centre panel.
                for y in range(8):
                    for x in range(8):
                        ring = abs(2 * x - 7) + abs(2 * y - 7)
                        if ring in (2, 8):
                            dyed[4 * 64 + y * 8 + x] = ramp[3 if ring == 8 else 4]
            result = original + dyed
            existing = shape(patch, slot)
            if existing == result:
                continue
            if existing and existing != original:
                return False  # Leave another mod's art alone.
            struct.pack_into("<II", patch, 128 + slot * 8, len(patch), len(result))
            patch.extend(result)
            changed = True
    if changed:
        archive.write_bytes(patch)
    return True
