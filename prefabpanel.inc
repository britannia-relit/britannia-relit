void group_preview(Canvas& c) {
	auto& g = ed.group;
	if (g.dragging) {
		int l = std::min(g.px, ed.px), t = std::min(g.py, ed.py), w = std::abs(g.px - ed.px), h = std::abs(g.py - ed.py);
		if (w > 1 && h > 1) {
			c.rect(l, t, w, h, 0x443cb29c);
			line_box(c, l, t, w, h, teal, 2);
		}
		if (!g.append) {
			return;
		}
	}
	if (g.mode == SelectionMode::Selected) {
		for (const auto& d : g.picked.parts) {
			for (const auto& f : d.edit.tiles) {
				int x, y;
				game()->get_shape_location(Tile_coord(f.x, f.y, 0), x, y);
				auto [l, t] = screen(x - 7, y - 7);
				auto [r, b] = screen(x + 1, y + 1);
				c.rect(l, t, r - l, b - t, 0x663cb29c);
			}
			auto* o = d.edit.object.get();
			if (o && o->get_chunk()) {
				auto rect   = game()->get_shape_rect(o);
				auto [l, t] = screen(rect.x, rect.y);
				auto [r, b] = screen(rect.x + rect.w, rect.y + rect.h);
				line_box(c, l - 1, t - 1, r - l + 2, b - t + 2, gold, 2);
			}
		}
		return;
	}
	if (g.mode == SelectionMode::Box) {
		return;
	}
	auto& a      = g.picked;
	int   turns  = g.turns;
	int   width  = turns % 2 ? a.depth() : a.width();
	int   height = turns % 2 ? a.width() : a.depth();
	auto  anchor = ed.pos;
	int   x, y;
	game()->get_shape_location(anchor, x, y);
	auto [l, t] = screen(x + 1 - width * 8, y + 1 - height * 8);
	auto [r, b] = screen(x + 1, y + 1);
	c.rect(l, t, r - l, b - t, 0x443cb29c);
	line_box(c, l, t, r - l, b - t, width > 64 || height > 64 ? red : teal, 2);

	for (auto& d : a.parts) {
		auto& e = d.edit;
		for (auto& tile : e.tiles) {
			auto p  = group_point(a, {tile.x, tile.y, 0}, turns, anchor);
			int  gx = x + (p.tx - anchor.tx) * 8, gy = y + (p.ty - anchor.ty) * 8;
			auto [sx, sy] = screen(gx - 7, gy - 7);
			auto [ex, ey] = screen(gx + 1, gy + 1);
			swatch(c, turn_floor(tile.after, turns), sx, sy, ex - sx, ey - sy, true);
		}
	}
	for (auto& d : a.parts) {
		auto& e = d.edit;
		if (!e.after.present) {
			continue;
		}
		const auto [id, p] = oriented_part(a, d, turns, anchor);
		auto* f            = id.sprite();
		if (!f) {
			continue;
		}

		int gx        = x + (p.tx - anchor.tx) * 8 - p.tz * 4 - f->get_xleft(),
			gy        = y + (p.ty - anchor.ty) * 8 - p.tz * 4 - f->get_yabove();
		auto [sx, sy] = screen(gx, gy);
		auto [ex, ey] = screen(gx + f->get_width(), gy + f->get_height());
		stamp(c, id, sx, sy, ex - sx, ey - sy, true);
	}
}

void group_toolbar(Canvas& c) {
	auto&     g = ed.group;
	const int y = ed.panels.frames[OptionsPane].y;
	box(c, 14, y, ed.width - 28, 82);
	ed.buttons.push_back({14, y, ed.width - 28, 82, None});
	pane_header(c, OptionsPane, 42);
	bool   selecting = g.mode == SelectionMode::Box, picked = g.mode == SelectionMode::Selected;
	string title = selecting                       ? "Group select"
				   : picked                        ? "Selection"
				   : g.mode == SelectionMode::Move ? "Move selection"
												   : "Place copy";
	text(c, 54, y + 10, title, 16, teal, Hd_text::bold);
	text(c, 211, y + 11,
		 selecting
				 ? "Click to add or remove items   ·   Drag to select   ·   Shift-drag adds"
				 : group_count(g.picked) + "   /   " + group_size(g.picked) + "   /   "
						   + (picked ? "Click to toggle   ·   Shift-drag adds" : "R turns   ·   Arrows adjust   ·   Enter places"),
		 15, ivory);
	int  x   = 26;
	auto add = [&](int w, int id, const string& name, bool on = false) {
		button_box(c, x, y + 41, w, 30, id, name, on);
		x += w + 7;
	};
	if (picked) {
		add(108, MoveGroup, "Move");
		add(127, CopyGroup, "Copy   Ctrl+C");
		add(127, TurnGroup, "Rotate   R");
		add(126, SavePrefab, "Save prefab", true);
		add(100, DeleteGroup, "Remove");
	} else if (!selecting) {
		add(110, StampGroup, "Place", true);
		add(130, TurnGroup, "Rotate   R");
		add(100, CycleSnap, "Snap " + to_string(ed.snap));
	}
	if (!g.clipboard.parts.empty() && (picked || selecting) && x + 270 < ed.width - 142) {
		add(125, PasteGroup, "Paste   Ctrl+V");
	}
	add(125, OpenPrefabs, "Prefabs   U");
	button_box(c, ed.width - 142, y + 41, 116, 30, CloseGroup, "Cancel   Esc");
}

void prefab_panel(Canvas& c) {
	auto& g      = ed.group;
	bool  naming = g.mode == SelectionMode::Name;
	int   w = naming ? 504 : 818, h = naming ? 238 : 484, x = (ed.width - w) / 2, y = (ed.height - h) / 2;
	box(c, x, y, w, h);
	ed.buttons.push_back({0, 0, ed.width, ed.height, None});
	text(c, x + 22, y + 17, naming ? "Save prefab" : "Prefab library", 22, gold, Hd_text::title);
	button_box(c, x + w - 62, y + 13, 42, 30, CloseGroup, "X");
	if (naming) {
		text(c, x + 22, y + 59, "Name", 15, teal);
		box(c, x + 123, y + 51, 359, 36, ink, gold);
		text(c, x + 133, y + 58, Hd_text::fit(g.title + "_", 16, 338), 16, ivory);
		text(c, x + 22, y + 108, "Category", 15, teal);
		button_box(c, x + 123, y + 101, 205, 32, PrefabKind, string(prefab_kinds[g.category]) + "   >", true);
		text(c, x + 348, y + 108, group_size(g.picked), 15, gold);
		text(c, x + 22, y + 149, "Saved in this project's worlds folder as a .prefab file.", 15, muted);
		button_box(c, x + 225, y + 187, 105, 34, CloseGroup, "Cancel");
		button_box(c, x + 340, y + 187, 142, 34, NamePrefab, "Save   Enter", true);
		return;
	}
	text(c, x + 22, y + 55, "Click a card to place a copy on the active layer. R rotates the preview.", 15, muted);
	if (g.files.empty()) {
		text(c, x + 50, y + 169, "Save your first prefab", 22, ivory, Hd_text::bold);
		text(c, x + 50, y + 211, "Select items, then choose Save prefab and give it a name.", 16, muted);
		button_box(c, x + 50, y + 264, 172, 34, SelectArea, "Group select   M", true);
	}
	for (int j = 0; j < int(g.cards.size()); ++j) {
		auto& a = g.cards[j];
		int   l = x + 19 + j % 3 * 262, t = y + 87 + j / 3 * 167;
		box(c, l, t, 253, 158, ink, ed.hover == PrefabFirst + j ? gold : border);
		text(c, l + 11, t + 11, Hd_text::fit(a.name, 16, 230, Hd_text::bold), 16, ivory, Hd_text::bold);
		if (a.parts.empty()) {
			text(c, l + 11, t + 72, Hd_text::fit(a.category, 14, 230), 14, red);
			continue;
		}
		int scale = std::max(1, std::min(16, 87 / std::max(a.width(), a.depth())));
		int left = l + (253 - a.width() * scale) / 2, top = t + 90 - a.depth() * scale / 2;
		for (auto& d : a.parts) {
			for (auto& f : d.edit.tiles) {
				swatch(c, f.after, left + (f.x - a.x0) * scale, top + (f.y - a.y0) * scale, scale, scale, false);
			}
		}
		for (auto& d : a.parts) {
			auto& p = d.edit.after;
			if (!p.present) {
				continue;
			}
			Item  id{d.shape, p.frame};
			auto* f = id.sprite();
			if (!f) {
				continue;
			}
			int u = left + (p.tile.tx - a.x0 + 1) * scale - (f->get_xleft() + 1 + p.tile.tz * 4) * scale / 8;
			int v = top + (p.tile.ty - a.y0 + 1) * scale - (f->get_yabove() + 1 + p.tile.tz * 4) * scale / 8;
			stamp(c, id, std::clamp(u, l + 3, l + 210), std::clamp(v, t + 31, t + 96),
				  std::max(1, std::min(90, f->get_width() * scale / 8)), std::max(1, std::min(70, f->get_height() * scale / 8)));
		}
		text(c, l + 11, t + 134, Hd_text::fit(a.category, 14, 135), 14, teal);
		text(c, l + 169, t + 134, group_size(a), 14, gold);
		ed.buttons.push_back({l, t, 253, 158, PrefabFirst + j});
	}
	button_box(c, x + 19, y + 433, 155, 33, SelectArea, "Group select   M");
	button_box(c, x + 520, y + 433, 95, 33, PrefabPrev, "< Prev");
	text(c, x + 627, y + 441, to_string(g.page + 1) + " / " + to_string(std::max(1, int(g.files.size() + 5) / 6)), 14, ivory);
	button_box(c, x + 704, y + 433, 95, 33, PrefabNext, "Next >");
}
