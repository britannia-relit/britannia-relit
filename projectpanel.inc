void project_panel(Canvas& c) {
	int w = ed.closing ? 540 : 810, h = ed.closing ? 188 : 506, x = (ed.width - w) / 2, y = (ed.height - h) / 2;
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, w, h);
	ed.buttons.push_back({0, 0, ed.width, ed.height, None});
	if (ed.closing) {
		text(c, x + 24, y + 22, "Save your world before quitting?", 21, gold, Hd_text::title);
		text(c, x + 24, y + 70, "Discard leaves the last saved version unchanged.", 15, ivory);
		button_box(c, x + 24, y + 124, 133, 36, ExitCancel, "Cancel   Esc");
		button_box(c, x + 167, y + 124, 139, 36, ExitDiscard, "Discard   D");
		button_box(c, x + 316, y + 124, 198, 36, ExitSave, "Save and quit   S", true);
		return;
	}
	text(c, x + 23, y + 17, ed.checking ? "Check world" : "Project & share", 22, gold, Hd_text::title);
	button_box(c, x + 693, y + 14, 95, 34, ProjectBack, "Back");
	c.rect(x + 21, y + 59, w - 42, 1, border);
	if (ed.checking) {
		const int count = ed.issues.size();
		text(c, x + 23, y + 75,
			 to_string(count) + (count == 250 ? "+" : "") + (count == 1 ? " warning" : " warnings")
					 + "    /    Current map, visible edits    /    Click a row to visit",
			 15, ivory);
		for (int j = 0; j < 8 && 8 * ed.issue_page + j < count; ++j) {
			auto& [p, message] = ed.issues[8 * ed.issue_page + j];
			int top            = y + 110 + j * 41;
			box(c, x + 22, top, 766, 37, ed.hover == IssueFirst + j ? 0xff344844 : ink, border);
			text(c, x + 34, top + 9, coordinates(p), 14, gold);
			text(c, x + 200, top + 9, Hd_text::fit(message, 15, 562), 15, ivory);
			ed.buttons.push_back({x + 22, top, 766, 37, IssueFirst + j});
		}
		text(c, x + 22, y + 460, "Route checks are local. Play through doors and patrols to verify.", 14, muted);
		button_box(c, x + 560, y + 451, 104, 34, IssuePrev, "< Prev");
		button_box(c, x + 677, y + 451, 111, 34, IssueNext, "Next >");
		return;
	}
	auto& p = ed.properties;
	text(c, x + 232, y + 23, host() + "    /    Relit   /   World format 8", 14, teal);
	const char* fields[] = {"Title", "Author", "Version", "Description"};
	for (int i = 0; i < 4; i++) {
		int v = y + 78 + 44 * i;
		text(c, x + 23, v + 8, fields[i], 15, ivory);
		box(c, x + 137, v, 405, 34, ink, ed.info_field == i ? gold : border);
		string val = p.text[i] + (ed.info_field == i ? "|" : "");
		if (ed.info_field == i) {
			while (!val.empty() && Hd_text::width(val, 15) > 384) {
				val.erase(0, 1);
			}
		}
		text(c, x + 147, v + 8, Hd_text::fit(val, 15, 385), 15, ivory);
		ed.buttons.push_back({x + 137, v, 405, 34, InfoFirst + i});
	}
	int a = x + 573, b = y + 77;
	box(c, a - 3, b - 3, 198, 126, ink, border);
	if (p.image.size() == 11520) {
		const auto* pal   = game()->get_pal();
		const int   mul   = pal->get_max_val() == 63 ? 4 : 1;
		auto        digit = [](char ch) {
			return ch <= '9' ? ch - '0' : ch - 'a' + 10;
		};
		for (int i = 0; i < 5760; ++i) {
			int k = digit(p.image[2 * i]) * 16 + digit(p.image[2 * i + 1]);
			c.rect(a + i % 96 * 2, b + i / 96 * 2, 2, 2,
				   0xff000000u | (pal->get_red(k) * mul << 16) | (pal->get_green(k) * mul << 8) | pal->get_blue(k) * mul);
		}
	} else {
		text(c, a + 51, b + 48, "No preview", 15, muted);
	}
	button_box(c, a, y + 210, 192, 34, CaptureShot, "Capture preview");
	c.rect(x + 21, y + 260, w - 42, 1, border);
	string start = "Campaign start";
	if (p.start) {
		start = coordinates(*p.start) + "    " + (p.hour < 10 ? "0" : "") + to_string(p.hour) + ":" + (p.minute < 10 ? "0" : "")
				+ to_string(p.minute);
	}
	text(c, x + 23, y + 277, "START    /    " + start, 14, teal, Hd_text::bold);
	button_box(c, x + 23, y + 306, 157, 33, StartHere, "Use here & now");
	if (p.start) {
		const char* names[] = {"As in game", "Clear", "Snow", "Storm", "Sparks", "Fog", "Overcast", "Clouds"};
		button_box(c, x + 189, y + 306, 199, 33, NextWeather, string("Weather   /   ") + names[1 + p.weather]);
		button_box(c, x + 398, y + 306, 87, 33, UseStart, "Visit");
		button_box(c, x + 495, y + 306, 76, 33, ClearStart, "Clear");
	}
	button_box(c, x + 594, y + 306, 194, 33, RunChecks, "Check world");
	c.rect(x + 21, y + 358, w - 42, 1, border);
	button_box(c, x + 23, y + 377, 136, 35, ImportFile, "Import file");
	button_box(c, x + 168, y + 377, 154, 35, ExportFile, "Export world");
	button_box(c, x + 331, y + 377, 137, 35, OpenFolder, "Open folder");
	button_box(c, x + 477, y + 377, 123, 35, RecoverWorld, "Recover");
	button_box(c, x + 609, y + 377, 179, 35, InfoSave, "Save as new copy", true);
	text(c, x + 23, y + 438, "The world file contains edits, project details and the preview. Game progress uses save slots.", 15,
		 muted);
	text(c, x + 23, y + 464, "Recover opens a copy of the last automatic snapshot for review.", 14, teal);
}
