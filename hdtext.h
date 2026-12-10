/* Native-resolution UI drawing. Copyright (C) 2026 Britannia Relit. GPL-2.0-or-later. */
#ifndef HDTEXT_H
#define HDTEXT_H

#include "common_types.h"
#include <string>

namespace Hd_text {
enum Face { body, bold, title };
bool available();
// Glyphs are rasterized at the requested pixel height and cached, with kerning.
int width(const std::string& text, int pixels, Face face = body);
std::string fit(const std::string& text, int pixels, int max_width, Face face = body);

class Canvas {
	uint32* pixels;
	int w, h;
public:
	Canvas(uint32* data, int width, int height) : pixels(data), w(width), h(height) {}
	void clear();
	void pixel(int x, int y, uint32 argb, unsigned coverage = 255);
	void rect(int x, int y, int width, int height, uint32 argb, int radius = 0);
	void text(const std::string& value, int x, int y, int size, uint32 argb, Face face = body, bool shadow = false);
};
}
#endif
