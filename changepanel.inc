uint32 change_color(ChangeKind kind) {
	switch (kind) {
	case ChangeKind::Added:
		return teal;
	case ChangeKind::Removed:
		return red;
	case ChangeKind::Edited:
		return gold;
	default:
		return 0xff8acbff;
	}
}

void pulse_pin(Canvas& c, int x, int y, int radius, uint32 color) {
	c.rect(x - radius - 1, y - radius - 1, 2 * radius + 3, 2 * radius + 3, ink, radius + 1);
	c.rect(x - radius, y - radius, 2 * radius + 1, 2 * radius + 1, color, radius);
}

void travel_panel(Canvas& c, const ChangeGuide& g) {
	constexpr int width = travel_size + 2 * travel_margin, height = travel_header + travel_size + travel_margin;
	auto [x, y] = pane_position(TravelPane, (ed.width - width) / 2, (ed.height - height) / 2, width, height);
	int l = x + travel_margin, t = y + travel_header;
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, width, height, 0xff142323, border);
	pane_header(c, TravelPane, travel_header);
	button_box(c, x + 39, y + 6, 71, 30, g.destination ? EggBack : ChangesBack, "Back");
	string title = g.scope.title.empty() ? "Map" : g.scope.title;
	string count;
	if (!g.scope.title.empty() || !g.points.empty() || ed.manager.from_details) {
		count = "   /   " + to_string(g.points.size());
	}
	const ChangeGuide::Pin* hit     = nullptr;
	auto                    target  = travel_target(g, &hit);
	bool                    blocked = !g.destination && !ed.world_hint.empty() && target == g.picked;
	string                  label   = blocked         ? ed.world_hint
									  : target        ? coordinates(*target)
									  : g.destination ? "Click to set target"
													  : "Click to travel";
	label                           = Hd_text::fit(label, 14, width - 352);
	int right                       = x + width - 15 - Hd_text::width(label, 14);
	int room                        = right - x - 136 - Hd_text::width(count, 16, Hd_text::bold);
	if (g.destination) {
		text(c, x + 121, y + 10, "Set destination", 16, gold, Hd_text::bold);
		button_box(c, x + 273, y + 6, 91, 30, EggZoom, g.local ? "World" : "Zoom in");
	} else {
		text(c, x + 121, y + 10, Hd_text::fit(title, 16, room, Hd_text::bold) + count, 16, gold, Hd_text::bold);
	}
	text(c, right, y + 12, label, 14, blocked ? red : ivory);
	line_box(c, l - 1, t - 1, travel_size + 2, travel_size + 2, border, 1);
	for (int j = 0; j < travel_size; ++j) {
		for (int i = 0; i < travel_size; ++i) {
			c.pixel(l + i, t + j, g.pixels[j * travel_size + i]);
		}
	}
	ed.buttons.push_back({l, t, travel_size, travel_size, TravelPick});
	auto here = game()->get_main_actor()->get_tile();
	auto project = [&](Tile_coord p) {
		return std::pair<int, int>{
				g.local ? (p.tx - g.left) * 8 + 4 : p.tx / travel_step, g.local ? (p.ty - g.top) * 8 + 4 : p.ty / travel_step};
	};
	auto [px, py] = project(here);
	int  pulse = SDL_GetTicks() / 270 % 3;
	for (const auto& pin : g.pins) {
		bool near = std::abs(px - pin.x) <= 5 && std::abs(py - pin.y) <= 5;
		pulse_pin(c, l + pin.x, t + pin.y, (near ? 8 : 4) + pulse, change_color(g.at(pin.index).kind));
	}
	px += l;
	py += t;
	if (!g.destination
		|| (g.map == game()->get_map()->get_num() && px >= l && py >= t && px < l + travel_size && py < t + travel_size)) {
		pulse_pin(c, px, py, 5, ivory);
		c.rect(px - 1, py - 1, 3, 3, ink);
	}
	if (g.destination && g.picked) {
		auto [a, b] = project(*g.picked);
		if (a >= 0 && b >= 0 && a < travel_size && b < travel_size) {
			line_box(c, l + a - 8, t + b - 8, 17, 17, ink, 3);
			line_box(c, l + a - 7, t + b - 7, 15, 15, gold, 2);
		}
	}
	if (target && !ed.panels.drag) {
		c.rect(ed.px - 7, ed.py - 1, 15, 3, ink);
		c.rect(ed.px - 1, ed.py - 7, 3, 15, ink);
		c.rect(ed.px - 6, ed.py, 13, 1, gold);
		c.rect(ed.px, ed.py - 6, 1, 13, gold);
		if (hit) {
			const auto& point = g.at(hit->index);
			string      title = point.title;
			if (hit->count > 1) {
				title += "   +" + to_string(hit->count - 1);
			}
			title = Hd_text::fit(title, 14, 280, Hd_text::bold);
			int w = Hd_text::width(title, 14, Hd_text::bold) + 22;
			int a = std::clamp(ed.px - w / 2, l + 4, l + travel_size - w - 4), b = ed.py < t + 54 ? ed.py + 19 : ed.py - 49;
			box(c, a, b, w, 30, ink, change_color(point.kind));
			text(c, a + 11, b + 6, title, 14, ivory, Hd_text::bold);
		}
	}
}

void change_panel(Canvas& c, const ChangeGuide& g) {
	if (g.travel) {
		travel_panel(c, g);
		return;
	}
	auto [x, y] = g.visiting ? pane_position(VisitPane, (ed.width - 850) / 2, ed.height - 84, 850, 68)
							 : pane_position(MapPane, (ed.width - 850) / 2, (ed.height - 522) / 2, 850, 522);
	int l = x + 22, r = x + 428, b = y + 75;
	int n     = int(g.matches.size());
	int pulse = int(2 + 2 * std::sin(double(SDL_GetTicks() % 1400) * 6.283185 / 1400));
	if (g.visiting) {
		auto  target = g.target();
		auto  color  = g.picked ? gold : change_color(g.focus().kind);
		int   gx, gy;
		game()->get_shape_location(target, gx, gy);
		auto [a, t] = screen(gx - 3, gy - 3);
		int rad     = 15 + pulse * 2;
		line_box(c, a - rad - 1, t - rad - 1, rad * 2 + 3, rad * 2 + 3, ink, 4);
		line_box(c, a - rad, t - rad, rad * 2 + 1, rad * 2 + 1, color, 2);
		int top = y;
		box(c, x, top, 850, 68, 0xfa142323, teal);
		pane_header(c, VisitPane, 68);
		text(c, x + 41, top + 10, Hd_text::fit(g.picked ? "Map position" : g.focus().title, 16, 311, Hd_text::bold), 16, color,
			 Hd_text::bold);
		string detail = (g.incoming() ? "Preview   /   " : "") + coordinates(target);
		if (!g.picked) {
			detail += "   /   " + to_string(g.selected + 1) + " of " + to_string(n);
		}
		text(c, x + 41, top + 37, Hd_text::fit(ed.world_hint.empty() ? detail : ed.world_hint, 14, 330), 14,
			 ed.world_hint.empty() ? ivory : red);
		if (n) {
			button_box(c, x + 365, top + 16, 55, 36, ChangesPrev, "<");
			button_box(c, x + 425, top + 16, 55, 36, ChangesNext, ">");
		}
		button_box(
				c, x + 488, top + 16, g.incoming() ? 340 : 95, 36, ChangesBack,
				g.incoming() ? "Back to map and end preview" : "Map");
		if (!g.incoming()) {
			button_box(c, x + 590, top + 16, 109, 36, ChangesReturn, "Go back");
			button_box(c, x + 706, top + 16, 122, 36, ChangesDone, ed.active ? "Edit here" : "Stay here", true);
		}
		return;
	}
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, 850, 522, 0xff142323, border);
	pane_header(c, MapPane, 56);
	button_box(c, x + 41, y + 13, 82, 33, ChangesBack, "Back");
	text(c, x + 138, y + 15, "Map", 24, gold, Hd_text::title);
	if (g.incoming()) {
		auto   file   = ed.manager.original ? "Original" : ed.manager.source.filename().string();
		string action = ed.manager.whole ? "Open" : ed.manager.replace ? "Replace selected" : "Add on top";
		text(c, x + 210, y + 22, Hd_text::fit(action + "   /   " + file, 15, 482), 15, ivory);
	} else {
		button_box(c, x + 207, y + 13, 159, 33, ChangesBase, "Since original", !g.saved);
		if (!ed.source_path.empty()) {
			button_box(c, x + 374, y + 13, 161, 33, ChangesSaved, "Since last save", g.saved);
		}
	}
	if (!g.scope.title.empty()) {
		text(c, x + 554, y + 20, Hd_text::fit(g.scope.title, 15, 274, Hd_text::bold), 15, teal, Hd_text::bold);
	} else if (!g.incoming()) {
		text(c, x + 554, y + 21, g.local ? "Double-click to jump" : "Click to zoom. Double-click to jump.", 14, muted);
	}
	c.rect(l, y + 58, 806, 1, border);
	line_box(c, l - 2, b - 2, chart_size + 4, chart_size + 4, border, 2);
	for (int j = 0; j < chart_size; ++j) {
		for (int i = 0; i < chart_size; ++i) {
			c.pixel(l + i, b + j, g.pixels[j * chart_size + i]);
		}
	}
	ed.buttons.push_back({l, b, chart_size, chart_size, ChangesPick});
	auto here = game()->get_main_actor()->get_tile();
	int  px = g.offset(here.tx, g.left), py = g.offset(here.ty, g.top);
	if (px >= 0 && py >= 0 && px < chart_size && py < chart_size) {
		c.rect(l + px - 9, b + py - 1, 19, 3, ivory);
		c.rect(l + px - 1, b + py - 9, 3, 19, ivory);
	}
	for (auto& pin : g.pins) {
		pulse_pin(c, l + pin.x, b + pin.y, 3 + pulse / 2, change_color(g.at(pin.index).kind));
	}
	if (n || g.picked) {
		auto pos = g.target();
		int  tx = g.offset(pos.tx, g.left), ty = g.offset(pos.ty, g.top);
		if (tx >= 0 && tx < chart_size && ty >= 0 && ty < chart_size) {
			pulse_pin(c, l + tx, b + ty, 4, g.picked ? gold : change_color(g.focus().kind));
			int size = 8 + pulse;
			line_box(c, l + tx - size, b + ty - size, size * 2 + 1, size * 2 + 1, ivory, 2);
		}
	}
	if (!g.local) {
		for (auto& pin : g.pins) {
			if (pin.label_width) {
				int x0 = l + pin.label_x, y0 = b + pin.label_y;
				box(c, x0, y0, pin.label_width, 21, ink, border);
				text(c, x0 + 5, y0 + 2, to_string(pin.count), 13, ivory, Hd_text::bold);
			}
		}
	}
	// Show the exact destination while aiming, including unmarked tiles.
	bool aiming
			= g.local && ed.hover == ChangesPick && ed.px >= l && ed.px < l + chart_size && ed.py >= b && ed.py < b + chart_size;
	if (aiming) {
		int x = (ed.px - l) / 8, y = (ed.py - b) / 8;
		line_box(c, l + x * 8, b + y * 8, 8, 8, gold, 1);
	}
	auto key = [&](int at, ChangeKind kind, const string& name) {
		pulse_pin(c, l + at + 5, y + 473, 4, change_color(kind));
		text(c, l + at + 16, y + 464, name, 13, ivory);
	};
	key(0, ChangeKind::Added, "Added");
	key(84, ChangeKind::Removed, "Removed");
	key(184, ChangeKind::Edited, "Edited");
	key(262, ChangeKind::Ground, "Terrain / floors");
	button_box(c, l, y + 488, 100, 27, ChangesWorld, "World", !g.local);
	button_box(c, l + 107, y + 488, 100, 27, ChangesLocal, "Close-up", g.local);
	if (here != g.start) {
		button_box(c, l + 218, y + 488, 166, 27, ChangesReturn, "Return to start");
	} else {
		text(c, l + 233, y + 493, "+   Your position", 14, muted);
	}
	auto filter = [&](int left, int width, int action, const string& title, const string& short_title, int count) {
		string number = "  " + to_string(count);
		bool   fits   = Hd_text::width(title + number, 14, Hd_text::bold) <= width - 10;
		button_box(c, left, b, width, 31, action, (fits ? title : short_title) + number, g.filter == action);
	};
	int total = int(g.points.size());
	filter(r, 82, ChangesAll, "All", "All", total);
	filter(r + 89, 149, ChangesItems, "Objects & NPCs", "Objects", total - g.ground_locations);
	filter(r + 245, 155, ChangesGround, "Terrain & floors", "Ground", g.ground_locations);
	int row = y + 127;
	text(c, r, row,
		 g.picked ? "Position   /   " + coordinates(*g.picked)
		 : n      ? to_string(g.selected + 1) + " of " + to_string(n) + " locations"
				  : "No locations",
		 15, ivory, Hd_text::bold);
	if (n) {
		button_box(c, r + 303, row - 6, 45, 29, ChangesPrev, "<");
		button_box(c, r + 355, row - 6, 45, 29, ChangesNext, ">");
	}
	for (int j = 0; j < change_rows; ++j) {
		int i = g.selected / change_rows * change_rows + j;
		if (i >= n) {
			break;
		}
		auto& p   = g.at(i);
		int   top = y + 160 + j * 40;
		box(c, r, top, 400, 36,
			!g.picked && i == g.selected ? 0xff304c48
			: ed.hover == ChangesRow + j ? 0xff223b36
										 : ink,
			!g.picked && i == g.selected ? teal : border);
		pulse_pin(c, r + 15, top + 17, 4, change_color(p.kind));
		auto name = p.title + (p.count > 1 ? "  (" + to_string(p.count) + ")" : "");
		text(c, r + 29, top + 9, Hd_text::fit(name, 14, 247), 14, ivory);
		auto pos = coordinates(p.tile);
		text(c, r + 388 - Hd_text::width(pos, 14), top + 9, pos, 14, muted);
		ed.buttons.push_back({r, top, 400, 36, ChangesRow + j});
	}
	if (!n) {
		text(c, r, y + 204, "No visible edits in this view.", 16, ivory);
		if (g.globals) {
			text(c, r, y + 238, "Global settings have no map location.", 14, muted);
		}
	}
	if (n || g.picked) {
		button_box(
				c, r, y + 413, 400, 44, ChangesJump,
				g.incoming() ? "Jump to preview   /   Enter"
				: g.picked   ? "Jump to position   /   Enter"
							 : "Jump to change   /   Enter",
				true);
	}
	string hint = n ? "Arrow keys browse locations." : "Hidden layers are excluded.";
	if (g.picked || !g.scope.title.empty()) {
		hint = g.local ? "Double-click a tile to jump there." : "Click to zoom. Double-click to jump.";
	} else if (n && !g.focus().layer.empty()) {
		hint = "Layer   /   " + g.focus().layer;
	}
	if (g.globals) {
		hint += "    + " + to_string(g.globals) + (g.globals == 1 ? " global setting" : " global settings");
	}
	if (aiming) {
		auto tile = Tile_coord(g.left + (ed.px - l) / 8, g.top + (ed.py - b) / 8, 0);
		hint      = coordinates(tile) + "    /    Double-click to jump";
	}
	if (!ed.world_hint.empty()) {
		hint = ed.world_hint;
	}
	text(c, r, y + 482, Hd_text::fit(hint, 14, 400), 14, ed.world_hint.empty() ? muted : red);
}
