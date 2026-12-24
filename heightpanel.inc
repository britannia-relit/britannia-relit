// Project the footprint onto the same raised surface used by ground_tile_at.
void height_preview(Canvas& c) {
	const auto& b    = ed.sculpt;
	auto&       land = Terrain::get();
	if ((!b.sizing && ed.over_ui) || ed.menu || (!b.texture && !land.active())) {
		return;
	}
	const auto   p         = (b.sizing || b.drawing) ? b.anchor : ed.pos;
	const int    direction = (b.mode == HeightUp) - (b.mode == HeightDown);
	const int    mode      = b.drawing ? b.direction : (SDL_GetModState() & SDL_KMOD_SHIFT) ? -direction : direction;
	const bool   erase     = b.drawing ? !b.direction : b.eraser != bool(SDL_GetModState() & SDL_KMOD_SHIFT);
	const uint32 color     = b.texture ? (erase ? gold : teal) : mode == 0 ? ivory : mode > 0 ? teal : gold;
	const double core      = b.texture ? (100 - b.softness) / 100.0 : b.leveling() ? (100 - b.edge) / 100.0 : 0.5;
	const int    gx = game()->tile_screen_x(p.tx) + 4, gy = game()->tile_screen_y(p.ty) + 4;
	auto         point = [&](double x, double y) {
		const double h = land.raised() ? land.at_px(float(p.tx * 8 + 4 + x), float(p.ty * 8 + 4 + y)) : 0;
		const double a = gx + x - h, d = gy + y - h;
		const int    i = int(std::floor(a)), j = int(std::floor(d));
		auto [sx, sy] = screen(i, j);
		auto [nx, ny] = screen(i + 1, j + 1);
		return std::pair{sx + int(std::lround((a - i) * (nx - sx))), sy + int(std::lround((d - j) * (ny - sy)))};
	};
	const auto [cx, cy] = point(0, 0);
	c.rect(cx - 2, cy - 2, 5, 5, ink);
	c.rect(cx - 1, cy - 1, 3, 3, color);
	const int n = 64 * b.radius;
	for (int i = 0; i < n; ++i) {
		const double angle = i * 6.283185307179586 / n;
		const double x = 8 * b.radius * std::cos(angle), y = 8 * b.radius * std::sin(angle);
		auto [sx, sy] = point(x, y);
		c.rect(sx - 1, sy - 1, 3, 3, 0x990c1616);
		c.rect(sx, sy, 2, 2, color);
		if (i % 6 == 0 && b.radius > 1 && core > 0 && core < 1) {
			auto [a, d] = point(x * core, y * core);
			c.rect(a, d, 2, 2, color);
		}
	}
}

string height_units(int q) {
	const char* fraction[] = {"", ".25", ".5", ".75"};
	return string(q < 0 ? "-" : "") + to_string(std::abs(q) / 4) + fraction[std::abs(q) % 4];
}

void texture_panel(Canvas& c) {
	const auto& b = ed.sculpt;
	const int   y = ed.panels.frames[OptionsPane].y, w = ed.width;
	box(c, 14, y, w - 28, 124);
	ed.buttons.push_back({14, y, w - 28, 124, None});
	pane_header(c, OptionsPane, 46);
	text(c, 53, y + 14, "TEXTURES", 14, teal, Hd_text::bold);
	auto control = [&](int x, const string& title, int less, int more) {
		button_box(c, x, y + 8, 30, 30, less, "-");
		text(c, x + 101 - Hd_text::width(title, 14, Hd_text::bold) / 2, y + 14, title, 14, ivory, Hd_text::bold);
		button_box(c, x + 172, y + 8, 30, 30, more, "+");
	};
	control(151, "Radius  " + to_string(b.radius) + (b.radius == 1 ? " tile" : " tiles"), RadiusLess, RadiusMore);
	control(371, "Softness  " + to_string(b.softness) + "%", PowerLess, PowerMore);
	button_box(c, w - 417, y + 8, 112, 30, TextureErase, "Erase", b.eraser);
	button_box(c, w - 296, y + 8, 145, 30, HeightTool, "Height    H");
	button_box(c, w - 142, y + 8, 113, 30, Cancel, "Done    P");
	const int step = (w - 50) / texture_count;
	for (int i = 0; i < texture_count; i++) {
		const int  code = i + 1, x = 29 + i * step;
		const bool selected = b.choice == i && !b.eraser;
		const int  id       = TextureChoice + i;
		box(c, x, y + 47, step - 7, 42, ed.hover == id ? 0xff344844 : ink, selected ? gold : border);
		ed.buttons.push_back({x, y + 47, step - 7, 42, id});
		for (int j = 0; j < 4; ++j) {
			const auto tile = texture_item(code, 3 + j % 2, 5 + j / 2);
			if (tile) {
				swatch(c, tile, x + 6 + (j % 2) * 16, y + 52 + (j / 2) * 16, 16, 16, false);
			}
		}
		text(c, x + 49, y + 58, recipes[code - 1].name, 15, selected ? gold : ivory, Hd_text::bold);
		text(c, x + step - 28, y + 60, to_string(i + 1), 13, muted);
	}
	const string hint = b.sizing ? "Drag right to grow or left to shrink    /    Release to set the radius"
								 : "Drag to paint    /    Shift reverses paint and erase    /    Middle-drag sets radius    /    "
								   "Wheel sets softness";
	text(c, 29, y + 97, hint, 14, muted);
	const auto p = b.sizing || b.drawing ? b.anchor : ed.pos;
	text(c, w - 130, y + 97, to_string(p.tx) + ", " + to_string(p.ty), 14, ivory);
}

void height_panel(Canvas& c) {
	const auto& b = ed.sculpt;
	if (b.texture) {
		texture_panel(c);
		return;
	}
	const int y = ed.panels.frames[OptionsPane].y, w = ed.width;
	box(c, 14, y, w - 28, 86);
	ed.buttons.push_back({14, y, w - 28, 86, None});
	pane_header(c, OptionsPane, 48);
	text(c, 51, y + 17, "HEIGHT", 12, teal, Hd_text::bold);
	button_box(c, 108, y + 10, 78, 31, HeightUp, "Raise", b.mode == HeightUp);
	button_box(c, 191, y + 10, 78, 31, HeightDown, "Lower", b.mode == HeightDown);
	button_box(c, 274, y + 10, 86, 31, HeightRestore, "Restore", b.mode == HeightRestore);
	button_box(c, 365, y + 10, 83, 31, HeightFlatten, "Flatten", b.mode == HeightFlatten);
	button_box(c, 453, y + 10, 63, 31, HeightZero, "Zero", b.mode == HeightZero);
	auto control = [&](int x, int width, const string& label, int less, int more, bool active) {
		button_box(c, x, y + 10, 29, 31, less, "-");
		text(c, x + (width - Hd_text::width(label, 14, Hd_text::bold)) / 2, y + 17, label, 14, active ? teal : ivory,
			 Hd_text::bold);
		button_box(c, x + width - 29, y + 10, 29, 31, more, "+");
	};
	control(529, 151, "Radius  " + to_string(b.radius), RadiusLess, RadiusMore, b.sizing);
	if (b.leveling()) {
		control(690, 172, "Edge  " + to_string(b.edge) + "%", PowerLess, PowerMore, false);
	} else if (b.mode == HeightRestore) {
		text(c, 707, y + 17, "Active layer only", 14, ivory);
	} else {
		control(690, 172, "Strength  " + height_units(b.strength), PowerLess, PowerMore, false);
	}
	button_box(c, w - 152, y + 10, 75, 31, TextureTool, "Paint  P");
	button_box(c, w - 72, y + 10, 46, 31, Cancel, "Done");
	const auto    p = b.sizing || b.drawing ? b.anchor : ed.pos;
	const TileKey key{ed.map, p.tx, p.ty};
	const int     q  = height_at(active_heights(), key) + height_at(b.stroke, key);
	const bool    on = Terrain::get().active();
	const string  hint
			= !on                       ? "Go outdoors and enable HD lighting and Hills to sculpt terrain"
			  : b.sizing                ? "Drag right to grow or left to shrink    /    Release to set radius    /    Esc cancels"
			  : b.mode == HeightFlatten ? "Drag to level at the start height    /    Shift reuses it    /    Wheel sets edge"
			  : b.mode == HeightZero    ? "Drag to level at zero    /    Middle-drag sets radius    /    Wheel sets edge"
			  : b.mode == HeightRestore
					  ? "Drag to fade this layer back to zero    /    Middle-drag changes radius"
					  : "Drag to sculpt    /    Shift reverses    /    Middle-drag sets radius    /    Wheel sets strength";
	string value = to_string(p.tx) + ", " + to_string(p.ty) + "     Layer  " + (q > 0 ? "+" : "") + height_units(q);
	if (b.leveling() && on) {
		const int target = b.mode == HeightZero ? 0 : flatten_target(p, b.drawing || (SDL_GetModState() & SDL_KMOD_SHIFT));
		value            = "Target  " + height_units(target) + "      " + value;
	}
	const int right = w - 29 - Hd_text::width(value, 14);
	text(c, 29, y + 54, Hd_text::fit(hint, 14, right - 46), 14, on ? muted : gold);
	text(c, right, y + 54, value, 14, ivory);
}
