/* Native-resolution UI drawing. Copyright (C) 2026 Britannia Relit. GPL-2.0-or-later. */
#ifdef HAVE_CONFIG_H
#include <config.h>
#endif
#include "hdtext.h"
#include "utils.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <tuple>
#include <vector>
#ifdef HAVE_FREETYPE2
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

namespace {
// Accept UTF-8 names, while preserving legacy Latin-1 game text.
std::vector<unsigned> decode(const std::string& value) {
	std::vector<unsigned> result;
	for (size_t i = 0; i < value.size();) {
		const unsigned c = static_cast<unsigned char>(value[i++]);
		unsigned code = c;
		const int count = c >= 0xf0 && c <= 0xf4 ? 3 : c >= 0xe0 && c <= 0xef ? 2 : c >= 0xc2 && c <= 0xdf ? 1 : 0;
		bool valid = count && i + count <= value.size();
		for (int j = 0; valid && j < count; ++j) valid = (static_cast<unsigned char>(value[i + j]) & 0xc0) == 0x80;
		if (valid) {
			code = c & ((1u << (6 - count)) - 1);
			for (int j = 0; j < count; ++j) code = (code << 6) | (static_cast<unsigned char>(value[i++]) & 0x3f);
		}
		result.push_back(code);
	}
	return result;
}
#ifdef HAVE_FREETYPE2
struct Glyph {
	int w = 0, h = 0, left = 0, top = 0, advance = 0;
	unsigned index = 0;
	std::vector<unsigned char> mask;
};
class Fonts {
	FT_Library library = nullptr;
public:
	std::array<FT_Face, 3> faces{};
	std::map<std::tuple<int, int, unsigned>, Glyph> glyphs;
	bool ready = false;
	Fonts() {
		if (FT_Init_FreeType(&library)) return;
		const char* names[] = {"LiberationSans-Regular.ttf", "LiberationSans-Bold.ttf", "LiberationSerif-Regular.ttf"};
		for (size_t i = 0; i < faces.size(); ++i) {
			const auto path = get_data_file_path(names[i]);
			if (FT_New_Face(library, path.c_str(), 0, &faces[i])) {
				std::cerr << "HD combat text: could not load " << path << '\n';
				return;
			}
		}
		ready = true;
	}
	~Fonts() {
		for (auto face : faces) if (face) FT_Done_Face(face);
		if (library) FT_Done_FreeType(library);
	}
	FT_Face set(Hd_text::Face face, int size) {
		auto f = faces[face];
		FT_Set_Pixel_Sizes(f, 0, std::clamp(size, 8, 160));
		return f;
	}
	const Glyph& glyph(Hd_text::Face face, int size, unsigned code) {
		auto key = std::make_tuple(int(face), size, code);
		if (auto found = glyphs.find(key); found != glyphs.end()) return found->second;
		Glyph g;
		auto f = set(face, size);
		g.index = FT_Get_Char_Index(f, code);
		if (!FT_Load_Glyph(f, g.index, FT_LOAD_RENDER)) {
			const auto& b = f->glyph->bitmap;
			g.w = b.width; g.h = b.rows;
			g.left = f->glyph->bitmap_left; g.top = f->glyph->bitmap_top;
			g.advance = int(f->glyph->advance.x >> 6);
			g.mask.resize(size_t(g.w) * g.h);
			for (int y = 0; y < g.h; ++y) {
				const auto* row = b.buffer + (b.pitch >= 0 ? y : g.h - 1 - y) * std::abs(b.pitch);
				for (int x = 0; x < g.w; ++x) g.mask[size_t(y) * g.w + x] = b.pixel_mode == FT_PIXEL_MODE_MONO
					? (row[x / 8] & (0x80 >> (x % 8)) ? 255 : 0) : row[x];
			}
		}
		return glyphs.emplace(key, std::move(g)).first->second;
	}
};
Fonts& fonts() { static Fonts cache; return cache; }
int kern(FT_Face face, unsigned previous, unsigned current) {
	FT_Vector delta{};
	if (previous && current && FT_HAS_KERNING(face)) FT_Get_Kerning(face, previous, current, FT_KERNING_DEFAULT, &delta);
	return int(delta.x >> 6);
}
#endif
}

namespace Hd_text {
bool available() {
#ifdef HAVE_FREETYPE2
	return fonts().ready;
#else
	return false;
#endif
}
int width(const std::string& text, int pixels, Face face) {
#ifdef HAVE_FREETYPE2
	if (!available()) return 0;
	const auto f = fonts().set(face, pixels);
	int length = 0;
	unsigned previous = 0;
	for (unsigned c : decode(text)) {
		const Glyph& g = fonts().glyph(face, pixels, c);
		length += kern(f, previous, g.index) + g.advance;
		previous = g.index;
	}
	return length;
#else
	(void)text; (void)pixels; (void)face;
	return 0;
#endif
}
std::string fit(const std::string& text, int pixels, int max_width, Face face) {
	if (width(text, pixels, face) <= max_width) return text;
	std::string result = text;
	while (!result.empty() && width(result + "...", pixels, face) > max_width) {
		size_t i = result.size() - 1;
		while (i > 0 && (static_cast<unsigned char>(result[i]) & 0xc0) == 0x80) --i;
		result.resize(i);
	}
	return result.empty() ? "" : result + "...";
}
void Canvas::clear() { std::fill_n(pixels, size_t(w) * h, 0); }
void Canvas::pixel(int x, int y, uint32 argb, unsigned coverage) {
	if (x < 0 || y < 0 || x >= w || y >= h || !coverage) return;
	const unsigned a = ((argb >> 24) * coverage + 127) / 255;
	if (!a) return;
	uint32& dest = pixels[size_t(y) * w + x];
	if (a == 255) { dest = argb; return; }
	const unsigned behind = ((dest >> 24) * (255 - a) + 127) / 255;
	const unsigned alpha = a + behind;
	uint32 out = alpha << 24;
	for (int shift : {0, 8, 16}) out |= ((((argb >> shift) & 255) * a + ((dest >> shift) & 255) * behind + alpha / 2) / alpha) << shift;
	dest = out;
}
void Canvas::rect(int x, int y, int width, int height, uint32 argb, int radius) {
	if (width <= 0 || height <= 0) return;
	radius = std::clamp(radius, 0, std::min(width, height) / 2);
	for (int yy = std::max(y, 0); yy < std::min(y + height, h); ++yy) {
		for (int xx = std::max(x, 0); xx < std::min(x + width, w); ++xx) {
			unsigned coverage = 255;
			if (radius) {
				const float dx = std::max(0.0f, std::abs(xx + 0.5f - (x + width / 2.0f)) - (width / 2.0f - radius));
				const float dy = std::max(0.0f, std::abs(yy + 0.5f - (y + height / 2.0f)) - (height / 2.0f - radius));
				if (dx > 0 && dy > 0) coverage = unsigned(255 * std::clamp(radius + 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f));
			}
			pixel(xx, yy, argb, coverage);
		}
	}
}
void Canvas::text(const std::string& value, int x, int y, int size, uint32 argb, Face face, bool shadow) {
#ifdef HAVE_FREETYPE2
	if (!available()) return;
	if (shadow) text(value, x + 1, y + 2, size, ((argb >> 24) * 3 / 4) << 24, face, false);
	const auto f = fonts().set(face, size);
	const int baseline = y + int(f->size->metrics.ascender >> 6);
	unsigned previous = 0;
	for (unsigned code : decode(value)) {
		const Glyph& g = fonts().glyph(face, size, code);
		x += kern(f, previous, g.index);
		for (int row = 0; row < g.h; ++row) for (int col = 0; col < g.w; ++col)
			pixel(x + g.left + col, baseline - g.top + row, argb, g.mask[size_t(row) * g.w + col]);
		x += g.advance;
		previous = g.index;
	}
#else
	(void)value; (void)x; (void)y; (void)size; (void)argb; (void)face; (void)shadow;
#endif
}
}
