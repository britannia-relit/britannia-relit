// Source-local IDs for optional scenery. GPL-2.0-or-later.
#ifndef RELIT_WORLDASSETS_H
#define RELIT_WORLDASSETS_H
#include "shapevga.h"

#include <SDL3/SDL.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace World_assets {
	struct Asset {
		int         id, flags, dims;
		std::string name;
	};

	inline std::map<int, Asset> bank;
	inline std::map<int, int>   slots;

	inline bool foreign(int s) {
		return bank.count(s) != 0;
	}

	inline int id(int s) {
		auto it = bank.find(s);
		return it == bank.end() ? s : it->second.id;
	}

	inline std::string number(int s) {
		return (foreign(s) ? "SI " : "") + std::to_string(id(s));
	}

	// Register references in the same read-only file used for the SI avatar
	// skins. Importing does not copy frames into the campaign patch. Sprite
	// data stays lazy and only the original source IDs go into a .world file.
	inline void attach(Shapes_vga_file& art, std::vector<std::pair<int, int>> imports) {
		bank.clear();
		slots.clear();
		const char* catalog = SDL_getenv("RELIT_SI_CATALOG");
		if (!catalog || !SDL_getenv("RELIT_LAYER_BASE")) {
			return;
		}
		std::ifstream in(catalog);
		std::string   line;
		int           slot = std::max(1270, art.get_num_shapes());
		while (std::getline(in, line)) {
			std::istringstream row(line);
			Asset              asset;
			if (!(row >> asset.id >> asset.flags >> asset.dims) || asset.id < 0 || asset.id >= 1024 || slots.count(asset.id)) {
				continue;
			}
			std::getline(row >> std::ws, asset.name);
			while (slot < c_max_shapes && art.is_shape_imported(slot)) {
				++slot;
			}
			if (slot >= c_max_shapes) {
				break;
			}
			slots[asset.id] = slot;
			imports.emplace_back(slot, asset.id);
			bank.emplace(slot++, asset);
		}
		if (bank.empty()) {
			return;
		}
		if (!art.import_shapes({"<SERPENT_STATIC>/shapes.vga", -1}, imports)) {
			bank.clear();
			slots.clear();
			return;
		}
		for (auto& [s, asset] : bank) {
			Shape_info info;
			// Decor only. No borrowed usecode, actors, traps or animated behaviours.
			info.set_3d(1 + (asset.dims & 7), 1 + ((asset.dims >> 3) & 7), asset.flags >> 5);
			info.set_solid(asset.flags & 8);
			info.set_light_source(asset.dims & 64);
			info.set_translucency(asset.dims & 128);
			info.set_shape_class(asset.id < 150 ? Shape_info::unusable : Shape_info::building);
			art.set_info(s, info);
		}
	}
}    // namespace World_assets
#endif
