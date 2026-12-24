// Layout belongs to this editor session only. A fold never changes the
// active tool, selection, undo stack, world settings or text being edited.
Pane front_panel() {
	if (ed.worlds) {
		if (ed.manager.page == Page::NewWorld) {
			return NewWorldPane;
		}
		if (ed.manager.guide) {
			if (ed.manager.guide->travel) {
				return TravelPane;
			}
			return ed.manager.guide->visiting ? VisitPane : MapPane;
		}
		if (ed.manager.page == Page::Preview) {
			return VisitPane;
		}
		return ed.managing && ed.manager.page == Page::Library ? LayersPane : WorldPane;
	}
	if (ed.designer) {
		return ed.marking ? RoutePane : CharacterPane;
	}
	if (ed.egg_dialog()) {
		if (ed.egg_draft && ed.egg_draft->destination) {
			return TravelPane;
		}
		if (ed.egg_draft && ed.egg_draft->library) {
			return EggLibraryPane;
		}
		return EggPane;
	}
	if (ed.help) {
		return HelpPane;
	}
	if (ed.floor_book) {
		return ed.builder ? BuildPane : FloorsPane;
	}
	if (ed.library) {
		return ItemsPane;
	}
	return ToolsPane;
}

bool folded_dialog() {
	return ed.panels.folded > OptionsPane;
}

void fold_panel(Pane pane) {
	auto& layout = ed.panels;
	if (pane == SidebarPane || pane == DetailsPane) {
		bool& folded = pane == SidebarPane ? layout.sidebar_folded : layout.details_folded;
		folded       = !folded;
		layout.drag  = NoPane;
		ed.buttons.clear();
		ed.hover = -1;
		return;
	}
	// The toolbar can remain visible underneath a library. Fold the
	// front window too, so no search field or dialog is left active.
	if (pane == ToolsPane) {
		pane = front_panel();
	}
	layout.folded = layout.folded == pane ? NoPane : pane;
	layout.drag   = NoPane;
	ed.menu       = 0;
	ed.buttons.clear();
	ed.hover = -1;
}

constexpr int tab_width = 206, tab_height = 38;

bool over_sidebar(Pane pane) {
	if (ed.menu || ed.panels.folded == ToolsPane || !(pane == SidebarPane ? editing_layers() : editing_details())) {
		return false;
	}
	const auto& frame  = ed.panels.frames[pane];
	bool        folded = pane == SidebarPane ? ed.panels.sidebar_folded : ed.panels.details_folded;
	int         w      = folded ? tab_width : frame.w;
	int         h      = folded ? tab_height : frame.h;
	return ed.px >= frame.x && ed.px < frame.x + w && ed.py >= frame.y && ed.py < frame.y + h;
}

bool over_sidebar() {
	return over_sidebar(SidebarPane) || over_sidebar(DetailsPane);
}

bool full_width(Pane pane) {
	return pane == ToolsPane || pane == OptionsPane || pane == RoutePane;
}

std::pair<int, int> pane_position(Pane pane, int x, int y, int w, int h) {
	auto& f = ed.panels.frames[pane];
	if (!f.moved) {
		f.x = x;
		f.y = y;
	}
	f.w = w;
	f.h = h;
	f.x = full_width(pane) ? x : std::clamp(f.x, 0, std::max(0, ed.width - w));
	f.y = std::clamp(f.y, 0, std::max(0, ed.height - h));
	// Keep both grips reachable even after a resize or an expansion
	// from a small tab. Wide bars slide past one another vertically.
	if (pane == OptionsPane) {
		const auto& tools = ed.panels.frames[ToolsPane];
		int         above = tools.y - h - 4, below = tools.y + tools.h + 4;
		if (f.y > above && f.y < below) {
			f.y = above >= 0 && (below + h > ed.height || f.y - above < below - f.y) ? above : below;
		}
	}
	if (ed.active && (pane == SidebarPane || pane == DetailsPane || pane == LayersPane)) {
		const auto& tools   = ed.panels.frames[ToolsPane];
		const auto& options = ed.panels.frames[OptionsPane];
		int         top     = tools.y + tools.h + 4;
		int         bottom  = options.y - h - 4;
		if (top <= bottom && ed.panels.folded != OptionsPane) {
			f.y = std::clamp(f.y, top, bottom);
		}
	}
	if (pane == RoutePane) {
		f.y = std::min(f.y, ed.height - 70 - h);
	}
	return {f.x, f.y};
}

void grab_panel(bool twice) {
	auto& layout      = ed.panels;
	layout.toggle     = ed.hover >= RollBar || twice;
	layout.drag       = Pane(ed.hover - (ed.hover >= RollBar ? RollBar : DragBar));
	const auto& frame = layout.frames[layout.drag];
	layout.start_x    = ed.px;
	layout.start_y    = ed.py;
	layout.grab_x     = ed.px - frame.x;
	layout.grab_y     = ed.py - frame.y;
	layout.moved      = false;
	ed.menu           = 0;
}

void move_panel() {
	auto& layout = ed.panels;
	if (!layout.moved && std::abs(ed.px - layout.start_x) < 4 && std::abs(ed.py - layout.start_y) < 4) {
		return;
	}
	auto& f      = layout.frames[layout.drag];
	layout.moved = f.moved = true;
	bool tab               = layout.folded == layout.drag || (layout.drag == SidebarPane && layout.sidebar_folded)
							 || (layout.drag == DetailsPane && layout.details_folded);
	f.x = !tab && full_width(layout.drag) ? 14
										  : std::clamp(ed.px - layout.grab_x, 0, std::max(0, ed.width - (tab ? tab_width : f.w)));
	f.y = std::clamp(ed.py - layout.grab_y, 0, std::max(0, ed.height - (tab ? tab_height : f.h)));
}
