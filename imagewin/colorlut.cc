/*
 *  colorlut.cc - Colour look-up tables (.cube files) for the finished image.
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

#ifdef HAVE_CONFIG_H
#	include <config.h>
#endif

#include "colorlut.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {
	uint16_t to_u16(float v) {
		return uint16_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535.0f));
	}

	// The table in the file: 'n' points along each axis (3D) or along the
	// one (1D), red fastest; input 'lo'..'hi' maps onto its first..last
	// point.
	struct Table {
		std::vector<float> rgb;
		int                n = 0;
		bool               is_3d = true;
		float              lo[3] = {0, 0, 0};
		float              hi[3] = {1, 1, 1};

		const float* at(int r, int g, int b) const {
			return &rgb[(size_t(b) * n * n + size_t(g) * n + r) * 3];
		}

		// Where input 'v' on axis 'c' falls among the points.
		float index_of(float v, int c) const {
			const float span = hi[c] - lo[c];
			const float t    = span > 0 ? (v - lo[c]) / span : 0.0f;
			return std::clamp(t, 0.0f, 1.0f) * float(n - 1);
		}

		// The colour for (r, g, b), interpolated.
		void sample(float r, float g, float b, float out[3]) const {
			if (!is_3d) {
				const float in[3] = {r, g, b};
				for (int c = 0; c < 3; c++) {
					const float x  = index_of(in[c], c);
					const int   i0 = int(x);
					const int   i1 = std::min(i0 + 1, n - 1);
					const float f  = x - float(i0);
					out[c]         = rgb[i0 * 3 + c] * (1 - f) + rgb[i1 * 3 + c] * f;
				}
				return;
			}
			const float x = index_of(r, 0), y = index_of(g, 1), z = index_of(b, 2);
			const int   x0 = int(x), y0 = int(y), z0 = int(z);
			const int   x1 = std::min(x0 + 1, n - 1), y1 = std::min(y0 + 1, n - 1), z1 = std::min(z0 + 1, n - 1);
			const float fx = x - float(x0), fy = y - float(y0), fz = z - float(z0);
			for (int c = 0; c < 3; c++) {
				const float c00 = at(x0, y0, z0)[c] * (1 - fx) + at(x1, y0, z0)[c] * fx;
				const float c10 = at(x0, y1, z0)[c] * (1 - fx) + at(x1, y1, z0)[c] * fx;
				const float c01 = at(x0, y0, z1)[c] * (1 - fx) + at(x1, y0, z1)[c] * fx;
				const float c11 = at(x0, y1, z1)[c] * (1 - fx) + at(x1, y1, z1)[c] * fx;
				const float c0  = c00 * (1 - fy) + c10 * fy;
				const float c1  = c01 * (1 - fy) + c11 * fy;
				out[c]          = c0 * (1 - fz) + c1 * fz;
			}
		}

		bool unit_domain() const {
			return lo[0] == 0 && lo[1] == 0 && lo[2] == 0 && hi[0] == 1 && hi[1] == 1 && hi[2] == 1;
		}
	};

	std::string trimmed(std::string s) {
		const size_t a = s.find_first_not_of(" \t\r\"");
		const size_t b = s.find_last_not_of(" \t\r\"");
		return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
	}
}    // namespace

Color_lut Color_lut::identity(int n) {
	Color_lut lut;
	lut.size = n;
	lut.rgba.resize(size_t(n) * n * n * 4);
	size_t i = 0;
	for (int b = 0; b < n; b++) {
		for (int g = 0; g < n; g++) {
			for (int r = 0; r < n; r++) {
				lut.rgba[i++] = to_u16(float(r) / float(n - 1));
				lut.rgba[i++] = to_u16(float(g) / float(n - 1));
				lut.rgba[i++] = to_u16(float(b) / float(n - 1));
				lut.rgba[i++] = 65535;
			}
		}
	}
	return lut;
}

bool Color_lut::load(const std::string& path) {
	rgba.clear();
	size    = 0;
	nearest = false;
	std::ifstream in(path);
	if (!in) {
		error = "can't open " + path;
		return false;
	}
	Table       table;
	int         n1 = 0;
	int         n3 = 0;
	std::string line;
	int         lineno = 0;
	while (std::getline(in, line)) {
		lineno++;
		const size_t hash = line.find('#');
		if (hash != std::string::npos) {
			// Our one directive, in a comment: "# FILTER nearest|linear".
			std::istringstream cs(line.substr(hash + 1));
			std::string        key;
			std::string        value;
			if (cs >> key >> value && key == "FILTER") {
				nearest = value == "nearest";
			}
			line.erase(hash);
		}
		std::istringstream ls(line);
		std::string        first;
		if (!(ls >> first)) {
			continue;
		}
		if (first == "TITLE") {
			std::string rest;
			std::getline(ls, rest);
			title = trimmed(rest);
		} else if (first == "LUT_3D_SIZE") {
			ls >> n3;
		} else if (first == "LUT_1D_SIZE") {
			ls >> n1;
		} else if (first == "DOMAIN_MIN") {
			ls >> table.lo[0] >> table.lo[1] >> table.lo[2];
		} else if (first == "DOMAIN_MAX") {
			ls >> table.hi[0] >> table.hi[1] >> table.hi[2];
		} else if (first == "LUT_3D_INPUT_RANGE" || first == "LUT_1D_INPUT_RANGE") {    // (Iridas's older header.)
			float lo = 0;
			float hi = 1;
			ls >> lo >> hi;
			for (int c = 0; c < 3; c++) {
				table.lo[c] = lo;
				table.hi[c] = hi;
			}
		} else {
			char*       end = nullptr;
			const float r   = std::strtof(first.c_str(), &end);
			float       g;
			float       b;
			if (!end || *end || !(ls >> g >> b)) {
				error = path + ":" + std::to_string(lineno) + ": expected three numbers or a keyword, got '" + trimmed(line) + "'";
				return false;
			}
			table.rgb.push_back(r);
			table.rgb.push_back(g);
			table.rgb.push_back(b);
		}
	}
	size_t expected;
	if (n3 > 0) {
		if (n3 < 2 || n3 > 128) {
			error = path + ": LUT_3D_SIZE " + std::to_string(n3) + " (2 to 128)";
			return false;
		}
		table.n     = n3;
		table.is_3d = true;
		expected    = size_t(n3) * n3 * n3;
	} else if (n1 > 0) {
		if (n1 < 2) {
			error = path + ": LUT_1D_SIZE " + std::to_string(n1);
			return false;
		}
		table.n     = n1;
		table.is_3d = false;
		expected    = size_t(n1);
	} else {
		error = path + ": no LUT_3D_SIZE (or LUT_1D_SIZE) line";
		return false;
	}
	if (table.rgb.size() != expected * 3) {
		error = path + ": " + std::to_string(table.rgb.size() / 3) + " colours, but the size says " + std::to_string(expected);
		return false;
	}
	// Straight across when it's a 3D table over 0-1; else sampled onto one.
	if (table.is_3d && table.unit_domain()) {
		size = table.n;
		rgba.resize(expected * 4);
		for (size_t i = 0; i < expected; i++) {
			rgba[i * 4]     = to_u16(table.rgb[i * 3]);
			rgba[i * 4 + 1] = to_u16(table.rgb[i * 3 + 1]);
			rgba[i * 4 + 2] = to_u16(table.rgb[i * 3 + 2]);
			rgba[i * 4 + 3] = 65535;
		}
		return true;
	}
	size = table.is_3d ? table.n : 33;
	rgba.resize(size_t(size) * size * size * 4);
	size_t i = 0;
	for (int b = 0; b < size; b++) {
		for (int g = 0; g < size; g++) {
			for (int r = 0; r < size; r++) {
				float out[3];
				table.sample(float(r) / float(size - 1), float(g) / float(size - 1), float(b) / float(size - 1), out);
				rgba[i++] = to_u16(out[0]);
				rgba[i++] = to_u16(out[1]);
				rgba[i++] = to_u16(out[2]);
				rgba[i++] = 65535;
			}
		}
	}
	return true;
}
