// UI uses native pixels. Keep the centre of the map visible during comparisons.
void toolbar(Canvas& c) {
	int w = ed.width;
	int y = pane_position(ToolsPane, 14, 10, w - 28, 50).second;
	box(c, 14, y, w - 28, 50);
	ed.buttons.push_back({14, y, w - 28, 50, None});
	pane_header(c, ToolsPane, 50);
	if (base_id()) {
		button_box(c, 52, y + 8, 92, 34, Worlds, "Worlds  W");
	} else {
		text(c, 50, y + 15, "World Builder", 14, gold, Hd_text::title);
	}
	button_box(c, 150, y + 8, 58, 34, TravelMap, "Map");
	button_box(c, 218, y + 8, 91, 34, CreateMenu, "Create   +", ed.menu == CreateMenu);
	button_box(c, 315, y + 8, 82, 34, EditMenu, "Edit  ...", ed.menu == EditMenu);
	const int right = w - 417;
	if (base_id()) {
		auto& current = ed.stack.layers[ed.stack.active];
		int   x = 412, width = right - x - 13;
		box(c, x, y + 8, width, 34, ed.hover == WorldPanels ? 0xff344844 : ink, ed.hover == WorldPanels ? gold : border);
		string title = (!current.visible ? "Hidden   " : current.locked ? "Locked   " : "") + current.name;
		string name  = current_title();
		text(c, x + 9, y + 8, Hd_text::fit((modified_world() ? "* " : "") + name, 13, width - 18), 13,
			 modified_world() ? gold : ivory);
		text(c, x + 9, y + 24, Hd_text::fit("K   /   " + title, 13, width - 18), 13, teal);
		ed.buttons.push_back({x, y + 8, width, 34, WorldPanels});
	} else {
		text(c, 418, y + 16, "Workshop", 15, teal, Hd_text::bold);
	}
	button_box(c, right, y + 8, 55, 34, Undo, "Undo");
	button_box(c, right + 60, y + 8, 55, 34, Redo, "Redo");
	c.rect(right + 123, y + 12, 1, 26, border);
	button_box(c, right + 128, y + 8, 77, 34, PauseWorld, ed.paused ? "Resume" : "Pause", ed.paused);
	button_box(c, right + 210, y + 8, 80, 34, Save, modified_world() ? "Save *" : "Save", true);
	button_box(c, right + 295, y + 8, 63, 34, Hide, "Play");
	button_box(c, right + 364, y + 8, 30, 34, Help, "?");
}

void tool_menu(Canvas& c) {
	const bool create = ed.menu == CreateMenu;
	int        x      = create ? 218 : 315;

	struct Option {
		int         id;
		const char* title;
		const char* key;
	};

	const Option create_tools[] = {
			{    Library,          "Items",       "B"},
			{     Floors,   "Paint floors",       "F"},
			{  FloorBook,  "Floor library",       "L"},
			{      Build,      "Buildings",       "D"},
			{      Beast,        "Animals",       "A"},
			{ PeopleTool,  "NPC generator",       "N"},
			{ HeightTool, "Terrain height",       "H"},
			{TextureTool,  "Paint terrain",       "P"},
			{  EnemyTool,        "Enemies", "Shift+A"},
			{  EggCreate,    "Trigger egg",       "J"},
			{OpenPrefabs, "Prefab library",       "U"}
    };
	const Option edit_tools[] = {
			{      Pick,                         "Select or move",    "Esc"},
			{     Erase,                                  "Erase",      "E"},
			{      Grid,      ed.grid ? "Hide grid" : "Show grid",      "G"},
			{  ShowEggs, ed.show_eggs ? "Hide eggs" : "Show eggs",      "T"},
			{      Undo,                                   "Undo", "Ctrl+Z"},
			{      Redo,                                   "Redo", "Ctrl+Y"},
			{      Help,                          "All shortcuts",     "F1"},
			{SelectArea,                           "Group select",      "M"}
    };
	auto* options = create ? create_tools : edit_tools;
	const int count   = create ? std::size(create_tools) - 2 * !base_id() : std::size(edit_tools) - !base_id();
	const bool group_hint = !create && base_id();
	const int height = 52 + count * 36 + (group_hint ? 20 : 0);
	int       bar     = ed.panels.frames[ToolsPane].y;
	int       y       = bar + 56 + height <= ed.height ? bar + 56 : std::max(0, bar - height - 6);
	box(c, x, y, 252, height, 0xff142323, border);
	ed.buttons.push_back({x, y, 252, height, None});
	text(c, x + 16, y + 11, create ? (base_id() ? host() : "Workshop") : "Editing tools", 15, teal, Hd_text::bold);
	for (int i = 0; i < count; ++i) {
		auto& option = options[i];
		int   b      = y + 40 + i * 36;
		if (ed.hover == option.id) {
			c.rect(x + 8, b, 236, 34, 0xff344844, 4);
		}
		text(c, x + 16, b + 7, option.title, 15, ivory);
		text(c, x + 228 - Hd_text::width(option.key, 14), b + 8, option.key, 14, gold);
		ed.buttons.push_back({x + 8, b, 236, 34, option.id});
	}
	if (group_hint) {
		text(c, x + 16, y + height - 31, "Click items or drag a box", 14, muted);
	}
}

void layer_eye(Canvas& c, int x, int y, bool visible, int action) {
	if (ed.hover == action) {
		c.rect(x - 16, y - 16, 32, 32, 0xff34534e, 4);
	}
	uint32 col = visible ? teal : muted;
	for (int i = -11; i <= 11; ++i) {
		int n = (121 - i * i) * 7 / 121;
		c.rect(x + i, y + n, 2, 2, col);
		c.rect(x + i, y - n, 2, 2, col);
	}
	if (visible) {
		c.rect(x - 3, y - 3, 8, 8, teal, 4);
	} else {
		for (int i = -10; i <= 10; i++) {
			c.rect(x + i, y - i, 2, 3, muted);
		}
	}
	ed.buttons.push_back({x - 17, y - 18, 34, 36, action});
}

void layer_lock(Canvas& c, int x, int y, bool locked, int action) {
	if (ed.hover == action) {
		c.rect(x - 16, y - 16, 32, 32, 0xff34534e, 4);
	}
	auto col = locked ? gold : muted;
	int  l   = x - (locked ? 5 : 0);
	c.rect(l, y - 10, 12, 10, col, 4);
	c.rect(l + 2, y - 8, 8, 8, ink, 2);
	c.rect(x - 7, y - 2, 16, 12, col, 2);
	c.rect(x, y + 1, 2, 5, ink);
	ed.buttons.push_back({x - 17, y - 18, 34, 36, action});
}

// A separate pin allows inspecting a layer without selecting it for edits.
void layer_map_pin(Canvas& c, int x, int y, int action) {
	bool hot   = ed.hover == action;
	auto color = hot ? gold : teal;
	if (hot) {
		c.rect(x - 13, y - 14, 26, 28, 0xff34534e, 4);
	}
	c.rect(x - 7, y - 10, 15, 15, color, 7);
	for (int i = 0; i < 7; ++i) {
		c.rect(x - 6 + i, y + 3 + i, 13 - i * 2, 1, color);
	}
	c.rect(x - 3, y - 6, 7, 7, ink, 3);
	ed.buttons.push_back({x - 14, y - 16, 28, 32, action});
}

// A small, non-modal list. No per-frame snapshot or stale object counts
// while the editor is adding and removing items in the active layer.
void layer_sidebar(Canvas& c) {
	if (ed.panels.sidebar_folded) {
		folded_tab(c, SidebarPane);
		return;
	}
	constexpr int width  = 248;
	const int     total  = int(ed.stack.layers.size());
	const int     rows   = std::min(total, layer_rows);
	const int     last   = last_layer_page();
	const int     height = 48 + rows * 37 + 44 + (last ? 36 : 0) + (ed.transfer ? 36 : 0);
	ed.layer_page        = std::clamp(ed.layer_page, 0, last);
	auto [x, y]          = pane_position(SidebarPane, ed.width - width - 14, 70, width, height);
	box(c, x, y, width, height, 0xfa142323, border);
	ed.buttons.push_back({x, y, width, height, None});
	pane_header(c, SidebarPane, 46);
	text(c, x + 39, y + 11, "Layers", 20, gold, Hd_text::title);
	button_box(c, x + 121, y + 8, 78, 30, LayerCompact, "Expand");
	button_box(c, x + 205, y + 8, 33, 30, WorldClose, "X");
	const int l = x + 9;
	for (int j = 0; j < rows; ++j) {
		int i = total - 1 - ed.layer_page * layer_rows - j;
		if (i < 0) {
			break;
		}
		auto&     layer    = ed.stack.layers[i];
		const int top      = y + 48 + j * 37;
		bool      selected = i == ed.stack.active;
		box(c, l, top, width - 18, 34,
			selected                      ? 0xff264743
			: ed.hover == SelectLayer + j ? 0xff203734
										  : ink,
			selected ? teal : border);
		ed.buttons.push_back({l, top, width - 18, 34, SelectLayer + j});
		layer_eye(c, l + 18, top + 17, layer.visible, SeeLayer + j);
		layer_map_pin(c, l + width - 68, top + 17, MapLayer + j);
		layer_lock(c, l + width - 36, top + 17, layer.locked, LockLayer + j);
		text(c, l + 38, top + 8, Hd_text::fit(layer.name, 14, width - 125, Hd_text::bold), 14,
			 !layer.visible ? muted
			 : selected     ? teal
							: ivory,
			 Hd_text::bold);
	}
	int b = y + 51 + rows * 37;
	if (last) {
		button_box(c, l, b, 40, 29, LayerPrev, "<");
		string page = to_string(ed.layer_page + 1) + " / " + to_string(last + 1);
		text(c, x + (width - Hd_text::width(page, 14)) / 2, b + 6, page, 14, muted);
		button_box(c, x + width - 49, b, 40, 29, LayerNext, ">");
		b += 36;
	}
	button_box(c, l, b, 141, 31, LayerNew, "+   New layer");
	button_box(c, x + 157, b, 82, 31, LayerSolo, solo_active() ? "Solo on" : "Solo", solo_active());
	if (ed.transfer) {
		button_box(c, l, b + 36, width - 18, 31, LayerTransfer, "Move item here", true);
	}
}

void layer_details(Canvas& c) {
	constexpr int width = 644;
	auto [x, y]         = pane_position(LayersPane, ed.width - width - 18, (ed.height - 538) / 2, width, 538);
	const int   l = x + 18, r = x + 425;
	const auto& stack = ed.stack;
	const int   total = int(stack.layers.size()), active = stack.active;
	box(c, x, y, width, 538, 0xff142323, border);
	ed.buttons.push_back({x, y, width, 538, None});
	pane_header(c, LayersPane, 56);
	text(c, x + 39, y + 14, "Layers", 23, gold, Hd_text::title);
	button_box(c, x + 263, y + 12, 64, 33, OnlineHelp, "Help");
	text(c, l + 105, y + 22,
		 Hd_text::fit(ed.active_world.empty() ? host() : ed.active_world, 15, 120) + (modified_world() ? "   *" : ""), 15, ivory);
	button_box(c, x + width - 310, y + 12, 135, 33, LayerCompact, "Compact   Tab");
	button_box(c, x + width - 169, y + 12, 106, 33, Worlds, "Worlds   W");
	button_box(c, x + width - 56, y + 12, 38, 33, WorldClose, "X");
	c.rect(l, y + 57, width - 36, 1, border);
	text(c, l + 4, y + 73, "Top wins", 14, teal, Hd_text::bold);
	button_box(c, l + 159, y + 66, 87, 29, LayerSolo, solo_active() ? "Solo on" : "Solo", solo_active());
	button_box(c, l + 256, y + 66, 34, 29, LayerPrev, "<");
	text(c, l + 304, y + 73, to_string(ed.layer_page + 1) + " / " + to_string(last_layer_page() + 1), 14, ivory);
	button_box(c, l + 354, y + 66, 34, 29, LayerNext, ">");
	for (int j = 0; j < layer_rows; ++j) {
		int i = total - 1 - ed.layer_page * layer_rows - j;
		if (i < 0) {
			break;
		}
		const auto& layer    = stack.layers[i];
		int         b        = y + 104 + j * 45;
		bool        selected = i == active;
		box(c, l, b, 388, 41, selected ? 0xff264743 : ed.hover == SelectLayer + j ? 0xff203734 : ink, selected ? teal : border);
		ed.buttons.push_back({l, b, 388, 41, SelectLayer + j});
		layer_eye(c, l + 22, b + 20, layer.visible, SeeLayer + j);
		layer_map_pin(c, l + 257, b + 20, MapLayer + j);
		layer_lock(c, l + 365, b + 20, layer.locked, LockLayer + j);
		text(c, l + 48, b + 11, Hd_text::fit(layer.name, 15, 190, Hd_text::bold), 15, layer.visible ? ivory : muted, Hd_text::bold);
		auto count = to_string(ed.counts.at(i));
		text(c, l + 335 - Hd_text::width(count, 14), b + 12, count, 14, selected ? teal : muted);
	}
	box(c, l, y + 378, 388, 38, ink, border);
	text(c, l + 13, y + 388, host() + "   /   Original world", 14, muted);
	text(c, l + 294, y + 388, "Read only", 14, muted);
	button_box(c, l, y + 429, 121, 34, LayerUndo, "Undo");
	button_box(c, l + 127, y + 429, 121, 34, LayerRedo, "Redo");
	button_box(c, l + 254, y + 429, 134, 34, LayerSave, "Save world", true);
	c.rect(x + 415, y + 71, 1, 393, border);
	button_box(c, r, y + 68, 201, 35, LayerNew, "+   New layer", true);
	button_box(c, r, y + 113, 96, 32, LayerUp, "Move up");
	button_box(c, r + 102, y + 113, 99, 32, LayerDown, "Move down");
	button_box(c, r, y + 152, 96, 32, LayerRename, "Rename");
	button_box(c, r + 102, y + 152, 99, 32, LayerCopy, "Duplicate");
	button_box(c, r, y + 191, 201, 32, LayerMerge, "Merge down");
	button_box(c, r, y + 230, 201, 32, LayerSplit, "Split by category");
	c.rect(r, y + 276, 201, 1, border);
	button_box(c, r, y + 290, 201, 32, LayerImport, "Import layers");
	button_box(c, r, y + 329, 201, 32, LayerExport, "Export selected");
	button_box(
			c, r, y + 378, 201, 35, LayerDelete, ed.pending == LayerDelete ? "Confirm delete" : "Delete",
			ed.pending == LayerDelete);
	button_box(c, r, y + 429, 201, 34, WorldClose, ed.active ? "Back to editor" : "Back to play");
	c.rect(l, y + 479, width - 36, 1, border);
	string hint = solo_active() ? "Solo is on. Click Solo again to restore layer visibility."
								: "Click the eye to show or hide. The padlock protects edits.";
	if (ed.hover >= MapLayer && ed.hover < MapLayer + layer_rows) {
		hint = "Show only this layer on the map.";
	}
	if (ed.hover == LayerCompact) {
		hint = "Keep Layers at the side while you edit the world.";
	}
	if (ed.hover == LayerSplit) {
		hint = "Separate floors, buildings, furnishings, lights, creatures and NPCs.";
	}
	if (ed.hover == LayerMerge) {
		hint = "Combine the selected layer with the visible layer below.";
	}
	if (ed.hover == LayerCopy) {
		hint = "Make a hidden copy for an alternate version.";
	}
	if (ed.hover == LayerExport) {
		hint = "Write this layer as a separate .layer file.";
	}
	if (ed.hover == LayerImport) {
		hint = "Choose a file to add its layers to this world.";
	}
	if (ed.transfer) {
		button_box(c, x + width - 180, y + 489, 162, 34, LayerTransfer, "Move item here", true);
		hint = "Choose a destination layer for " + label(ed.transfer->get_shapenum());
	}
	text(c, l, y + 495, Hd_text::fit(ed.world_hint.empty() ? hint : ed.world_hint, 14, width - (ed.transfer ? 210 : 43)), 14,
		 ed.pending == LayerDelete ? red : ivory);
}

void layer_panel(Canvas& c) {
	if (ed.compact_layers) {
		layer_sidebar(c);
	} else {
		layer_details(c);
	}
	if (ed.naming) {
		const int x = (ed.width - 644) / 2, y = (ed.height - 538) / 2;
		ed.buttons.clear();
		c.rect(0, 0, ed.width, ed.height, 0x9905090b);
		box(c, x + 61, y + 171, 522, 184, 0xff142323, teal);
		text(c, x + 81, y + 186,
			 ed.naming == LayerNew      ? "New layer"
			 : ed.naming == LayerRename ? "Rename layer"
										: "Export layer",
			 21, gold, Hd_text::title);
		box(c, x + 81, y + 231, 482, 39, ed.replace_layer_name ? 0xff315450 : ink, teal);
		text(c, x + 94, y + 241, Hd_text::fit(ed.layer_text + (ed.replace_layer_name ? "" : "|"), 16, 450), 16, ivory);
		text(c, x + 82, y + 299, Hd_text::fit(ed.world_hint.empty() ? "Type a name and press Enter" : ed.world_hint, 14, 254), 14,
			 muted);
		button_box(c, x + 348, y + 288, 96, 36, LayerCancel, "Cancel");
		button_box(
				c, x + 453, y + 288, 110, 36, LayerUse,
				ed.naming == LayerNew      ? "Create"
				: ed.naming == LayerRename ? "Rename"
										   : "Export",
				true);
	}
}
