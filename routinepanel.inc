// Daily activities and point picking for the character designer.
string location_text(Tile_coord t) {
	return to_string(t.tx) + ", " + to_string(t.ty);
}

void routine_map(Canvas& c) {
	auto&       a   = ed.marked;
	const auto& pts = a.points;
	const int   w = ed.width, b = ed.height - 66;
	auto        pixel = [](Tile_coord t) {
		int x, y;
		game()->get_shape_location(t, x, y);
		return screen(x - 3, y - 3);
	};
	auto [x, y]         = pixel(ed.mark);
	auto [next, unused] = pixel({ed.mark.tx + 1, ed.mark.ty, 0});
	int half            = std::clamp(abs(next - x) / 2, 3, 36);
	if (a.mode == People::Garden && !pts.empty()) {
		auto [l, t] = pixel(pts[0]);
		auto [r, u] = pixel(pts.size() == 2 ? pts[1] : ed.mark);
		if (l > r) {
			std::swap(l, r);
		}
		if (t > u) {
			std::swap(t, u);
		}
		c.rect(l - half, t - half, r - l + 2 * half, u - t + 2 * half, 0x4432cfa0);
		line_box(c, l - half, t - half, r - l + 2 * half, u - t + 2 * half, teal, 2);
	}
	if (a.mode == People::Local || a.mode == People::Nearby) {
		auto t      = pts.empty() ? ed.mark : pts[0];
		int  dist   = a.mode == People::Local ? a.radius : 12;
		auto [l, v] = pixel({t.tx - dist, t.ty - dist, 0});
		auto [r, u] = pixel({t.tx + dist, t.ty + dist, 0});
		line_box(c, l - half, v - half, r - l + 2 * half, u - v + 2 * half, teal, 2);
	}
	if ((a.mode == People::Patrol || a.mode == People::Worker) && pts.size() > 1) {
		for (size_t i = 0; i < pts.size(); ++i) {
			auto [l, t] = pixel(pts[i]);
			auto [r, u] = pixel(pts[(i + 1) % pts.size()]);
			const int n = std::clamp(std::max(abs(l - r), abs(t - u)) / 10, 1, 1000);
			for (int j = 1; j < n; ++j) {
				c.rect(l + (r - l) * j / n - 1, t + (u - t) * j / n - 1, 4, 4, 0xff85ebc4, 2);
			}
		}
	}
	for (size_t i = 0; i < pts.size(); ++i) {
		auto [u, v] = pixel(pts[i]);
		if (u < -18 || v < -18 || u > w + 18 || v > ed.height + 18) {
			continue;
		}
		box(c, u - 14, v - 14, 28, 28, ink, teal);
		text(c, u - (i < 9 ? 5 : 10), v - 10, to_string(i + 1), 16, gold, Hd_text::bold);
	}
	line_box(c, x - half, y - half, half * 2, half * 2, gold, 2);
	int bar = pane_position(RoutePane, 14, 10, w - 28, 55).second;
	box(c, 14, bar, w - 28, 55);
	ed.buttons.push_back({14, bar, w - 28, 55, None});
	pane_header(c, RoutePane, 55);
	text(c, 53, bar + 15, People::movements[a.mode], 19, gold, Hd_text::bold);
	string prompt = a.mode == People::Garden    ? "Click two opposite corners"
					: a.mode == People::Worker  ? "Click workstations in order"
					: a.mode == People::Patrol  ? "Click stops in walking order"
					: a.mode == People::Citizen ? "Click places to visit"
					: a.mode == People::Indoor  ? "Choose a floor under a roof"
												: "Choose a location";
	text(c, 230, bar + 19, prompt, 15, ivory);
	button_box(c, w - 396, bar + 11, 102, 32, UndoStop, "Undo pin");
	button_box(c, w - 288, bar + 11, 70, 32, ClearStops, "Clear");
	button_box(c, w - 212, bar + 11, 80, 32, RoutineBack, "Cancel");
	button_box(c, w - 126, bar + 11, 98, 32, RoutineAccept, "Done", true);
	box(c, 14, b, w - 28, 53);
	ed.buttons.push_back({14, b, w - 28, 53, None});
	text(c, 30, b + 17, location_text(ed.mark) + "    /    " + to_string(pts.size()) + " marked", 15, teal);
	text(c, 251, b + 17,
		 ed.warning.empty() ? "Right mouse walks     Arrows aim     Space adds a pin     Backspace undoes     Enter finishes"
							: ed.warning,
		 14, ed.warning.empty() ? ivory : red);
}

void routine_panel(Canvas& c) {
	if (ed.marking) {
		routine_map(c);
		return;
	}
	auto [x, y]       = pane_position(CharacterPane, (ed.width - 960) / 2, (ed.height - 548) / 2, 960, 548);
	const int   l     = x + 24;
	auto&       a     = current_activity();
	auto&       r     = ed.plan;
	const auto* clock = game()->get_clock();
	const int   hour = clock->get_hour(), now = People::period(hour);
	auto        two_digits = [](int n) {
		return (n < 10 ? "0" : "") + to_string(n);
	};
	string time = two_digits(hour) + ":" + two_digits(clock->get_minute());
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, 960, 548, 0xff142323, border);
	pane_header(c, CharacterPane, 60);
	text(c, x + 42, y + 17, "Daily routine", 25, gold, Hd_text::title);
	text(c, l + 200, y + 24, Hd_text::fit(ed.draft.name, 16, 160), 16, ivory);
	text(c, l + 372, y + 24, "Now   " + time + "   /   " + People::shifts[now], 15, teal, Hd_text::bold);
	button_box(c, x + 647, y + 15, 118, 35, RoutineAll, "All day", !r.daily);
	button_box(c, x + 772, y + 15, 164, 35, RoutineDay, "Daily schedule", r.daily);
	c.rect(l, y + 64, 912, 1, border);
	if (r.daily) {
		constexpr const char* ranges[] = {"06–12", "12–18", "18–21", "21–06"};
		for (int i = 0; i < 4; i++) {
			int  u        = l + i * 230;
			bool selected = i == ed.shift;
			box(c, u, y + 79, 222, 70, selected ? 0xff28504a : ink, selected ? teal : border);
			text(c, u + 13, y + 90, People::shifts[i], 16, selected ? teal : ivory, Hd_text::bold);
			text(c, u + 149, y + 91, ranges[i], 14, muted);
			text(c, u + 13, y + 117, People::movements[r.slots[i].mode], 14, gold);
			if (i == now) {
				box(c, u + 145, y + 113, 65, 25, teal, teal);
				text(c, u + 159, y + 117, "NOW", 13, ink, Hd_text::bold);
			}
			ed.buttons.push_back({u, y + 79, 222, 70, PeriodButton + i});
		}
	} else {
		text(c, l, y + 86, "One activity throughout the day", 20, teal, Hd_text::bold);
		text(c, l, y + 119,
			 "Choose Daily schedule for different locations and activities in the morning, afternoon, evening and night.", 15,
			 ivory);
	}
	text(c, l, y + 169, r.daily ? string("Editing   /   ") + People::shifts[ed.shift] : "Behaviour", 17, teal, Hd_text::bold);
	if (r.daily && ed.shift != now) {
		text(c, l + 247, y + 170,
			 string("Current period   /   ") + People::shifts[now] + "     ·     " + People::movements[r.slots[now].mode], 15,
			 gold);
	}
	for (int i = 0; i < 8; i++) {
		button_box(c, l + (i % 4) * 230, y + 200 + (i / 4) * 46, 222, 39, ModeButton + i, People::movements[i], i == a.mode);
	}
	static const char* hints[]
			= {"Explore up to 12 tiles from the starting point. Choose a location to use a different centre.",
			   "Stand at the starting point, or walk to a marked spot and stay there.",
			   "Stay under a connected roof. Start indoors or mark a floor tile in the building.",
			   "Stay within a small area around the starting point or a marked location.",
			   "Mark two opposite corners. Once inside, the character stays within the rectangle.",
			   "Walk the numbered stops in order and repeat. Mark 2 to 12 clear tiles.",
			   "Visit nearby streets, counters and tables, or mark specific destinations to visit in random order.",
			   "Mark 1 to 12 workstations. The character approaches each in turn, works and pauses."};
	text(c, l, y + 306, hints[a.mode], 15, ivory);
	box(c, l, y + 345, 912, 126, ink, border);
	text(c, l + 17, y + 359,
		 a.mode == People::Garden   ? "Garden boundary"
		 : a.mode == People::Worker ? "Workstations"
		 : a.mode >= People::Patrol ? "Destinations"
									: "Location",
		 16, teal, Hd_text::bold);
	string desc;
	if (a.points.empty()) {
		desc = a.mode == People::Citizen ? "Automatic local visits"
			   : a.mode <= People::Local ? r.home.tx < 0 ? "Use the placement tile" : "Home   " + location_text(r.home)
										 : "No points marked yet";
	} else {
		for (auto t : a.points) {
			if (!desc.empty()) {
				desc += "    /    ";
			}
			desc += location_text(t);
		}
	}
	text(c, l + 17, y + 392, Hd_text::fit(desc, 15, 583), 15, ivory);
	if (a.mode == People::Local) {
		text(c, l + 17, y + 433, "Radius", 14, muted);
		button_box(c, l + 94, y + 425, 33, 30, Smaller, "-");
		text(c, l + 144, y + 432, to_string(a.radius) + " tiles", 14, ivory);
		button_box(c, l + 206, y + 425, 33, 30, Larger, "+");
	} else {
		text(c, l + 17, y + 432, "Map pins stay in place when you move the character.", 14, muted);
	}
	button_box(c, l + 629, y + 387, 87, 38, ClearStops, "Clear");
	button_box(c, l + 725, y + 387, 169, 38, RoutineMap, "Mark on map", true);
	c.rect(l, y + 490, 912, 1, border);
	text(c, l, y + 513, Hd_text::fit(ed.warning.empty() ? "Save the routine, then apply or place your character." : ed.warning, 15, 505), 15,
		 ed.warning.empty() ? muted : red);
	button_box(c, x + 540, y + 502, 110, 34, OnlineHelp, "Online help");
	button_box(c, x + 660, y + 502, 100, 34, RoutineBack, "Cancel");
	button_box(c, x + 770, y + 502, 166, 34, RoutineAccept, "Use routine", true);
}
