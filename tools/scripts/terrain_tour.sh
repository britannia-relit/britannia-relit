#!/bin/sh
# Copyright (C) 2026 Britannia Relit. Distributed under the GNU GPL, version 2 or
# later, like Exult.
#
# terrain_tour.sh - Screenshots for judging the relief (terrain.h): the same
# places in Black Gate at dawn, noon and dusk, with the hills at a level.
#
#   tools/scripts/terrain_tour.sh <exult> <level> <out-dir>
#
# <level> is off, subtle, normal or bold.  Run it once with 'off' and once
# with another level and compare the folders.  With 'off' the pictures
# should match those of a build without the hills (bar the faintest
# shading: the lighting keeps surface normals a little less finely now).
# Load or start a Black Gate game as usual; the script waits for it, then
# teleports and shoots by itself, and quits at the end.
#
# With ImageMagick, to see how much differs between two runs:
#   for f in a/*.png; do compare -metric AE "$f" "b/${f#a/}" null: 2>&1; echo " ${f#a/}"; done

set -e
if [ $# -ne 3 ]; then
	echo "usage: $0 <exult> <off|subtle|normal|bold> <out-dir>" >&2
	exit 1
fi
exult=$1
level=$2
out=$3
mkdir -p "$out"

# name x y: where the Avatar stands (places from the F8 window).
places="
trinsic 1040 2214
britain 871 1413
paws 827 1736
cove 1559 1357
minoc 1672 503
vesper 2182 1129
yew 500 471
abbey 333 334
meadow 1160 808
forest 216 936
ford 1096 1328
dunes 2430 968
"

script="wait 3000; terrain $level; wait 500"
set -- $places
while [ $# -ge 3 ]; do
	name=$1
	x=$2
	y=$3
	shift 3
	for t in "6 30 dawn" "12 0 noon" "18 30 dusk"; do
		set -- $t "$@"
		script="$script; tp $x $y 0; time $1 $2; wait 1500; shot $out/${name}_$3.png"
		script="$script; view 16; wait 300; shot $out/${name}_$3_contours.png; view 0"
		shift 3
	done
done
script="$script; terrain check; wait 500; quit"

EXULT_DEV_SCRIPT=$script exec "$exult"
