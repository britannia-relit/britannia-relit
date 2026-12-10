#!/usr/bin/env python3
#
#  Copyright (C) 2026  Britannia Relit
#
#  This program is free software; you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation; either version 2 of the License, or
#  (at your option) any later version.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
"""spv_to_msl.py - Make the Metal version of a lighting shader, for macOS.

    spv_to_msl.py [--metallib] SPIRV_CROSS IN.frag.spv.h OUT.frag.msl.h

Reads the SPIR-V words from IN (the header glslc wrote), has spirv-cross
translate them to Metal Shading Language and writes OUT, which defines
'<name>_frag_msl', the source as a string.  SDL compiles it when the
lighting starts (imagewin/lightrender.cc).

With --metallib, OUT also defines '<name>_frag_metallib', the shader
compiled ahead by Apple's compiler (xcrun metal), which the game gives SDL
instead.  It is compiled for size (-Os): the big shaders (lighting, water,
air) then take seconds, not minutes, for the driver to finish for AMD and
Intel graphics on the first start, which looked like a hang.  It is built
for macOS $MACOSX_DEPLOYMENT_TARGET (10.15 if unset).

Each shader's bindings are taken as Metal's slots as they are
(--msl-decoration-binding): set 2, binding n becomes texture and sampler n,
and set 3, binding n becomes buffer n, which is the order SDL's Metal
backend binds them in.
"""

import os
import re
import struct
import subprocess
import sys
import tempfile


def metallib(msl, tmp):
	"""The bytes of MSL compiled to a Metal library."""
	metal = os.path.join(tmp, "lib.metal")
	air = os.path.join(tmp, "lib.air")
	lib = os.path.join(tmp, "lib.metallib")
	with open(metal, "w", encoding="utf-8") as f:
		f.write(msl)
	target = os.environ.get("MACOSX_DEPLOYMENT_TARGET") or "10.15"
	subprocess.run(
		[
			"xcrun", "-sdk", "macosx", "metal", "-std=macos-metal2.1", f"-mmacosx-version-min={target}",
			"-Os", "-w", "-c", metal, "-o", air,
		],
		check=True,
	)
	subprocess.run(["xcrun", "-sdk", "macosx", "metallib", air, "-o", lib], check=True)
	return open(lib, "rb").read()


def main():
	args = sys.argv[1:]
	want_lib = bool(args) and args[0] == "--metallib"
	if want_lib:
		args = args[1:]
	if len(args) != 3:
		sys.exit(__doc__)
	spirv_cross, src, dst = args
	text = open(src, encoding="utf-8").read()
	match = re.search(r"uint32_t\s+(\w+)_spv\s*\[\]\s*=\s*\{([^}]*)\}", text)
	if not match:
		sys.exit(f"{src}: no SPIR-V array found")
	name = match.group(1)
	words = [int(w, 16) for w in re.findall(r"0x[0-9a-fA-F]+", match.group(2))]

	with tempfile.TemporaryDirectory() as tmp:
		spv = os.path.join(tmp, "shader.spv")
		metal = os.path.join(tmp, "shader.metal")
		with open(spv, "wb") as f:
			f.write(struct.pack(f"<{len(words)}I", *words))
		subprocess.run(
			[spirv_cross, spv, "--msl", "--msl-version", "20100", "--msl-decoration-binding", "--output", metal],
			check=True,
		)
		msl = open(metal, encoding="utf-8").read()
		lib = metallib(msl, tmp) if want_lib else None

	delim = "msl"
	while f"){delim}\"" in msl:
		delim += "_"
	with open(dst, "w", encoding="utf-8") as f:
		f.write(f"// Made from {os.path.basename(src)} by spv_to_msl.py; don't edit.\n")
		f.write("#pragma once\n")
		f.write(f'const char {name}_msl[] = R"{delim}(\n{msl}){delim}";\n')
		if lib is not None:
			f.write(f"const unsigned char {name}_metallib[] = {{\n")
			for i in range(0, len(lib), 16):
				f.write("\t" + ",".join(f"0x{b:02x}" for b in lib[i : i + 16]) + ",\n")
			f.write("};\n")


if __name__ == "__main__":
	main()
