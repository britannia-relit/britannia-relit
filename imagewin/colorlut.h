/*
 *  colorlut.h - Colour look-up tables (.cube files) for the finished image.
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

#ifndef COLORLUT_H
#define COLORLUT_H

#include <cstdint>
#include <string>
#include <vector>

/*
 *  A 3D colour look-up table: for a grid of input colours, the colour each
 *  becomes.  Read from .cube files as DaVinci Resolve, Nuke and the rest
 *  write them (Adobe's format: a header, then red varying fastest, green,
 *  blue).  post.frag samples it as a 3D texture over the finished image,
 *  so the table's input is the display colour (sRGB, 0-1).
 */
struct Color_lut {
	std::string title;
	int         size = 0;    // Texels along each axis.
	// size^3 texels of RGBA, red varying fastest, then green, then blue,
	// 16 bits a channel; alpha 65535.
	std::vector<uint16_t> rgba;
	// Sample it nearest-neighbour rather than trilinearly: for a table
	// that quantises (a posterize, a fixed palette), whose steps linear
	// sampling would blend into ramps.  Set by a "# FILTER nearest" line
	// in the file (a comment, so other tools read the file as before).
	bool        nearest = false;
	std::string error;    // Why load() failed.

	// Read a .cube file.  A 1D table is spread into a 3D one, and a table
	// over another domain than 0-1 is resampled over 0-1.
	bool load(const std::string& path);
	// The table that changes nothing, 'size' texels along each axis.
	static Color_lut identity(int size);

	bool empty() const {
		return rgba.empty();
	}
};

#endif
