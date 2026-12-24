#include "managerpanel.inc"

string world_status() {
	return modified_world() ? "Unsaved changes" : ed.active_world.empty() ? "Read-only base" : "Saved";
}

// Live counts cover visible edits. Expand also includes hidden records and compares against the file.
void details_sidebar(Canvas& c) {
	if (ed.panels.details_folded) {
		folded_tab(c, DetailsPane);
		return;
	}
	constexpr int width = 248, height = 431;
	auto [x, y] = pane_position(DetailsPane, 14, 70, width, height);
	box(c, x, y, width, height, 0xfa142323, border);
	ed.buttons.push_back({x, y, width, height, None});
	pane_header(c, DetailsPane, 46);
	text(c, x + 39, y + 11, "Details", 20, gold, Hd_text::title);
	button_box(c, x + 121, y + 8, 78, 30, DetailsExpand, "Expand");
	button_box(c, x + 205, y + 8, 33, 30, DetailsClose, "X");

	const int l = x + 9;
	refresh_detail_counts();
	const auto& counts = ed.detail_counts;
	size_t      changes = 0;
	for (size_t count : counts) {
		changes += count;
	}
	string amount = to_string(changes);
	text(c, l + 5, y + 48, "Total changes", 15, ivory, Hd_text::bold);
	text(c, x + width - 14 - Hd_text::width(amount, 15, Hd_text::bold), y + 48, amount, 15, teal, Hd_text::bold);

	int         top    = y + 77;
	auto        group  = [&](int i, const string& title, int first, const string& left, int second, const string& right) {
		const int row_height = (i == 1 || i == 3) ? 69 : 51;
		bool shown = !(ed.stack.hidden & part_groups[i]);
		size_t    total      = counts[first] + counts[second] + (i == 1 ? counts[Furniture] : i == 3 ? counts[EggsPart] : 0);
		string    number     = shown ? to_string(total) : "Hidden";
		box(c, l, top, width - 18, row_height, ink, border);
		ed.buttons.push_back({l + 36, top, width - 90, 27, MapGroup + i});
		layer_eye(c, l + 18, top + 16, shown, ManageVisible + i);
		layer_lock(c, l + width - 36, top + 16, ed.stack.locked & part_groups[i], ManageLock + i);
		text(c, l + 38, top + 7, title, 14, ed.hover == MapGroup + i ? gold : shown ? ivory : muted, Hd_text::bold);
		text(c, l + 193 - Hd_text::width(number, 14, Hd_text::bold), top + 7, number, 14, shown && total ? teal : muted,
			 Hd_text::bold);
		auto stat = [&](int x, int row, const string& name, int part) {
			string value = !shown ? "-" : (bit(part) & look_parts) ? (counts[part] ? "Custom" : "Base") : to_string(counts[part]);
			int    w     = Hd_text::width(value, 13);
			ed.buttons.push_back({x - 3, row - 2, 107, 18, MapPart + part});
			text(c, x, row, Hd_text::fit(name, 13, 97 - w), 13, ed.hover == MapPart + part ? gold : muted);
			text(c, x + 101 - w, row, value, 13, shown && counts[part] ? ivory : muted);
		};
		stat(l + 10, top + 29, left, first);
		stat(l + 119, top + 29, right, second);
		if (i == 1) {
			stat(l + 10, top + 47, "Furniture", Furniture);
		} else if (i == 3) {
			stat(l + 10, top + 47, "Eggs", EggsPart);
		}
		top += row_height + 3;
	};
	group(0, "Terrain", Heights, "Heights", Paint, "Paint");
	group(1, "Architecture", FloorsPart, "Floors", Structures, "Buildings");
	group(2, "Population", PeoplePart, "NPCs", AnimalsPart, "Creatures");
	group(3, "Environment", LightsPart, "Lights", Vegetation, "Plants");
	group(4, "Atmosphere", Look, "Lighting", WeatherPart, "Weather");
	button_box(c, l, top + 6, width - 18, 31, ShowChanges, "Map");
}

void world_panel(Canvas& c) {
	if (ed.manager.page != Page::Library) {
		manager_panel(c);
		return;
	}
	auto [x, y] = pane_position(WorldPane, (ed.width - 850) / 2, (ed.height - 522) / 2, 850, 522);
	const int l = x + 22, r = x + 380;
	c.rect(0, 0, ed.width, ed.height, 0x99040e10);
	box(c, x, y, 850, 522, 0xff142323, border);
	pane_header(c, WorldPane, 56);
	text(c, x + 39, y + 15, "World Manager", 22, gold, Hd_text::title);
	button_box(c, x + 220, y + 14, 150, 32, ProjectTools, "Project & share");
	button_box(c, x + 380, y + 14, 165, 32, ShowChanges, "Map");
	button_box(c, x + 555, y + 14, 126, 32, Layers, "Layers   K");
	button_box(c, x + 691, y + 14, 82, 32, OnlineHelp, "Help");
	button_box(c, x + 790, y + 14, 38, 32, WorldClose, "X");
	c.rect(l, y + 57, 806, 1, border);
	c.rect(x + 358, y + 74, 1, 365, border);

	text(c, l, y + 74, "OPEN NOW", 14, teal, Hd_text::bold);
	string title = ed.active_world.empty() && !modified_world() ? "Original " + host() : world_name(current_title());
	text(c, l, y + 96, Hd_text::fit(title, 21, 312, Hd_text::bold), 21, ivory, Hd_text::bold);
	string status = world_status();
	if (!ed.active_world.empty() || modified_world()) {
		status += "    /    " + to_string(ed.overview.visible) + " of " + to_string(ed.overview.layers) + " layers visible";
	}
	text(c, l, y + 126, status, 14, modified_world() ? gold : muted);
	for (int i = 0; i < 6; ++i) {
		int b = y + 158 + i * 22;
		text(c, l, b, overview_names[i], 14, ivory);
		auto value = Hd_text::fit(ed.overview.rows[i], 14, 172);
		text(c, l + 310 - Hd_text::width(value, 14), b, value, 14, value == "Original" ? muted : teal);
	}
	button_box(c, l, y + 302, 157, 33, ManageCurrent, "Details & export");
	button_box(c, l + 165, y + 302, 147, 33, ManageOriginal, "View original");
	c.rect(l, y + 352, 312, 1, border);
	text(c, l, y + 368, "NEXT LAUNCH", 14, teal, Hd_text::bold);
	button_box(c, l + 213, y + 361, 99, 29, ManageStartup, "Change");
	for (int i = 0; i < 2; ++i) {
		int    mode    = i ? startup.edit : startup.play;
		string name    = startup_file(mode);
		bool   missing = startup_missing(mode);
		int    b       = y + 396 + i * 23;
		text(c, l, b, i ? "Editor" : "Play", 14, muted);
		text(c, l + 69, b, Hd_text::fit((missing ? "Missing   /   " : "") + world_name(name), 14, 242), 14, missing ? red : ivory);
	}

	button_box(c, r, y + 70, 139, 32, ManageWorlds, "Saved worlds", !ed.browse_parts);
	button_box(c, r + 147, y + 70, 125, 32, ManageParts, "Saved parts", ed.browse_parts);
	bool create = can_create_world() && !ed.browse_parts;
	int pages = (int(ed.world_files.size()) + files_page - 1) / files_page;
	if (pages > 1) {
		button_box(c, r + 303, y + 71, 32, 30, WorldPrev, "<");
		text(c, r + 348, y + 78, to_string(ed.world_page + 1) + " / " + to_string(pages), 14, muted);
		button_box(c, r + 415, y + 71, 32, 30, WorldNext, ">");
	}
	if (ed.world_files.empty()) {
		text(c, r, y + 151, ed.browse_parts ? "No parts saved yet." : "No worlds saved yet.", 17, ivory);
		text(c, r, y + 181,
			 ed.browse_parts ? "Export terrain, lighting or layers from Details & export."
			 : create        ? "Create a new world below or save a copy of the open one."
							 : "Save a copy below to keep your changes.",
			 14, muted);
	}
	string hint = ed.importing      ? "Choose a file to add its layers to the open world."
				  : ed.browse_parts ? "Choose a part to see how it affects your open world."
									: "Select a world to compare it before opening. Hold V to see the original map.";
	for (int j = 0; j < files_page; ++j) {
		int i = ed.world_page * files_page + j;
		if (i >= int(ed.world_files.size())) {
			break;
		}
		auto&  path = ed.world_files[i];
		string file = path.filename().string();
		bool   open = path == ed.source_path;
		string tag;
		if (ed.browse_parts) {
			tag = path.extension() == ".look" ? "Lighting / weather" : path.extension() == ".terrain" ? "Terrain" : "Layers";
		} else {
			if (open) {
				tag = modified_world() ? "Edited" : "Open";
			}
			if (file == startup_file(startup.play)) {
				tag += tag.empty() ? "Play starts here" : "   /   Play";
			}
		}
		int  height = create ? 32 : 37;
		int  b      = y + 115 + j * (height + 4);
		int  top    = b + (height - 18) / 2;
		bool hover = ed.hover == ManageFile + j;
		box(c, r, b, 447, height, hover ? 0xff304c48 : open ? 0xff213d39 : ink, hover ? gold : open ? teal : border);
		int tw = Hd_text::width(tag, 13, Hd_text::bold);
		text(c, r + 12, top, Hd_text::fit(path.stem().string(), 15, 391 - tw), 15, open ? teal : ivory);
		text(c, r + 409 - tw, top + 1, tag, 13, ed.browse_parts ? muted : teal, Hd_text::bold);
		text(c, r + 421, top - 1, ">", 16, hover ? gold : muted);
		ed.buttons.push_back({r, b, 447, height, ManageFile + j});
		if (hover) {
			hint = file + "    /    Review changes";
		}
	}
	if (create) {
		button_box(c, r, y + 335, 447, 34, ManageNewWorld, "+   Create new Black Gate world");
		if (ed.hover == ManageNewWorld) {
			hint = "Start with the original Black Gate map and one empty layer.";
		}
	}
	text(c, r, y + 376, "Save a copy of the open world", 14, teal, Hd_text::bold);
	box(c, r, y + 400, 312, 37, ink, ed.typing ? gold : border);
	ed.buttons.push_back({r, y + 400, 312, 37, LayerName});
	text(c, r + 10, y + 409,
		 ed.save_name.empty() && !ed.typing ? "Name or automatic date"
											: Hd_text::fit(ed.save_name + (ed.typing ? "|" : ""), 15, 288),
		 15, ed.typing ? ivory : muted);
	button_box(c, r + 322, y + 400, 125, 37, LayerSave, "Save as", true);
	if (ed.typing || ed.hover == LayerSave) {
		hint = "Creates a new file. Existing versions are kept.";
	}
	c.rect(l, y + 458, 806, 1, border);
	text(c, l, y + 478, Hd_text::fit(ed.world_hint.empty() ? hint : ed.world_hint, 15, 796), 15,
		 ed.world_hint.empty()                  ? muted
		 : ed.world_hint.find("Exported ") == 0 ? teal
												: red);
}
