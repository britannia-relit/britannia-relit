#pragma once
#include "gbuffer.h"
#include "garden-depth.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace relit {
	enum class Relief {
		None,
		Prone,
		Stone,
		Crown,
		Pine,
		Reeds,
		Weeds,
		Pads,
		Bough,
		Alligator,
		Wisp,
		Ash,
		Debris,
		Boulder,
		Skull,
		Bone,
		BareTree,
		Sapling,
		Fallen,
		Stump,
		Briar,
		Shrub,
		Well,
		Souls,
		Firepit,
		Winch,
		Throne,
		Arm,
		GoldScatter,
		Fern,
		CaveRock,
		StandingStone,
		Crop,
		Blades,
		Cactus,
		LeafyPlant,
		Mushroom,
		Pumpkin,
		BridgeFigure,
		Topiary,
		Telescope,
		Basin,
		Bed,
		Quilt,
		Futon,
		Tombstone,
		Statue,
		Serpent,
		Shattered,
		Spout,
		Trough,
		StoneBasin,
		Pedestal,

		Altar,
		Plinth,
		Curtain,
		Banner,
		Tapestry,
		Step,
		Stairwell,
		Ladder,
		Table,
		Desk,
		Seat,
		Shelf,
		Picture,
		Harp,
		ParrotStand,
		StandingTrophy,
		TrophySouth,
		TrophyEast,
		Cannon,
		Cannonball,
		Fixture,
		Vessel,
		Backpack,
		Bag,
		Basket,
		Bucket,
		WateringCan,
		Cauldron,
		Keg,
		Cask,
		WineTub,
		WinePress,
		Dish,
		Paper,
		Utensil,
		Food,
		Dough,
		Meal,
		DeskItem,
		Book,
		WheatSack,
		Hay,
		Loom,
		SpinningWheel,
		Harpsichord,
		Xylophone,
		InstrumentStand,
		WinchDrum,
		Chest,
		Rug,
		Carpet,

		Ferryman,
		Alembic,
		MiningMachine,
		Mechanism,
		Millstone,
		SwordStone,
		RockingHorse,
		Oracle,
		BlackrockSerpent,
		HandDrum,
		FluxAnalyzer,
		Jawbone,
		Nest,
		Scale,
		Planet,
		Bell,
		Assimilator,
		Engine,
		BirdCage,
		MagicTelescope,
		Conveyor,
		LogSaw,
		MillSaw,
		HandBellows,
		CuttingBlock,
		Guillotine,
		StrengthTester,
		Lute,
		Horn,
		MusicBox,
		MusicPlayer,
		FurnaceGrate,
		FeedBelt,
		Bellows,

		Sword,
		Dagger,
		Polearm,
		Axe,
		Hammer,
		Flail,
		Bow,
		Crossbow,
		Musket,
		Wand,
		Cord,
		HandTool,
		ArrowBundle,
		Shot,

		Shield,
		SpikedShield,
		Helm,
		Cuirass,
		Leggings,
		Gauntlets,
		Boots,
		Gorget,

		Campfire,
		Flame,
		FireJet,
		RoastingSpit,
		BurningUrn,

		SmallSkull,
		Skeleton,
		Limb,
		Rubble,
		Shard,
		Scrap,

		Mast,
		Sail,
		Prow,
		ShipRail,
		Hull,
		Hatch,
		Anchor,
		Deck,
		IceRaft,
		CartBed,
		CartRail,
		Harness,
		DraftHorse,
		CartWheel,
		WagonWheel,
		WagonFloor,
		WagonSide,
		WagonEnd,
		WagonRoof,

		// Architectural surfaces keep the original box and shadow volume.
		Door,
		Wall,
		Fortress,
		Window,
		Shutter,
		Fence,
		Crate,
		Barrel,
		Pillar,
		BridgeRail,
		Marble,

		Cyclops
	};

	inline bool surface_profile(Relief r) {
		return r >= Relief::Door && r <= Relief::Marble;
	}

	inline bool sculpted_profile(Relief r) {
		return r >= Relief::StandingStone && r <= Relief::WagonRoof;
	}

	// Black Gate reuses these four flecks elsewhere for flat stains. The
	// yellow scatter surrounding the giant tree at (233,1642) is local.
	inline bool tree_gold(int frame, int tx, int ty, int lift) {
		const int f = frame & 31;
		return f >= 12 && f <= 15 && lift == 0 && tx >= 223 && tx <= 239 && ty >= 1635 && ty <= 1649;
	}

	inline const char* scenery_name(Relief r) {
		switch (r) {
		case Relief::Ferryman:
			return "ferryman";
		case Relief::Alembic:
			return "alembic";
		case Relief::MiningMachine:
			return "mining-machine";
		case Relief::Mechanism:
			return "mechanism";
		case Relief::Millstone:
			return "millstone";
		case Relief::SwordStone:
			return "sword-stone";
		case Relief::RockingHorse:
			return "rocking-horse";
		case Relief::Oracle:
			return "oracle";
		case Relief::BlackrockSerpent:
			return "blackrock-serpent";
		case Relief::HandDrum:
			return "hand-drum";
		case Relief::FluxAnalyzer:
			return "flux-analyzer";
		case Relief::Jawbone:
			return "jawbone";
		case Relief::Nest:
			return "nest";
		case Relief::Scale:
			return "scale";
		case Relief::Planet:
			return "planet";
		case Relief::Bell:
			return "bell";
		case Relief::Assimilator:
			return "assimilator";
		case Relief::Engine:
			return "engine";
		case Relief::BirdCage:
			return "bird-cage";
		case Relief::MagicTelescope:
			return "magic-telescope";
		case Relief::Lute:
			return "lute";
		case Relief::Horn:
			return "horn";
		case Relief::MusicBox:
			return "music-box";
		case Relief::MusicPlayer:
			return "music-player";
		case Relief::FurnaceGrate:
			return "furnace-grate";
		case Relief::FeedBelt:
			return "feed-belt";
		case Relief::Bellows:
			return "bellows";
		case Relief::Sword:
			return "sword";
		case Relief::Dagger:
			return "dagger";
		case Relief::Polearm:
			return "polearm";
		case Relief::Axe:
			return "axe";
		case Relief::Hammer:
			return "hammer";
		case Relief::Flail:
			return "flail";
		case Relief::Bow:
			return "bow";
		case Relief::Crossbow:
			return "crossbow";
		case Relief::Musket:
			return "musket";
		case Relief::Wand:
			return "wand";
		case Relief::Cord:
			return "cord";
		case Relief::HandTool:
			return "hand-tool";
		case Relief::ArrowBundle:
			return "arrow-bundle";
		case Relief::Shot:
			return "shot";
		case Relief::Conveyor:
			return "conveyor";
		case Relief::LogSaw:
			return "log-saw";
		case Relief::MillSaw:
			return "mill-saw";
		case Relief::HandBellows:
			return "hand-bellows";
		case Relief::CuttingBlock:
			return "cutting-block";
		case Relief::Guillotine:
			return "guillotine";
		case Relief::StrengthTester:
			return "strength-tester";
		case Relief::Shield:
			return "shield";
		case Relief::SpikedShield:
			return "spiked-shield";
		case Relief::Helm:
			return "helm";
		case Relief::Cuirass:
			return "cuirass";
		case Relief::Leggings:
			return "leggings";
		case Relief::Gauntlets:
			return "gauntlets";
		case Relief::Boots:
			return "boots";
		case Relief::Gorget:
			return "gorget";
		case Relief::Campfire:
			return "campfire";
		case Relief::Flame:
			return "flame";
		case Relief::FireJet:
			return "fire-jet";
		case Relief::RoastingSpit:
			return "roasting-spit";
		case Relief::BurningUrn:
			return "burning-urn";
		case Relief::SmallSkull:
			return "small-skull";
		case Relief::Skeleton:
			return "skeleton";
		case Relief::Limb:
			return "limb";
		case Relief::Rubble:
			return "rubble";
		case Relief::Shard:
			return "shard";
		case Relief::Scrap:
			return "scrap";
		case Relief::Mast:
			return "mast";
		case Relief::Sail:
			return "sail";
		case Relief::Prow:
			return "prow";
		case Relief::ShipRail:
			return "ship-rail";
		case Relief::Hull:
			return "hull";
		case Relief::Hatch:
			return "hatch";
		case Relief::Anchor:
			return "anchor";
		case Relief::Deck:
			return "deck";
		case Relief::IceRaft:
			return "ice-raft";
		case Relief::CartBed:
			return "cart-bed";
		case Relief::CartRail:
			return "cart-rail";
		case Relief::Harness:
			return "harness";
		case Relief::DraftHorse:
			return "draft-horse";
		case Relief::CartWheel:
			return "cart-wheel";
		case Relief::WagonWheel:
			return "wagon-wheel";
		case Relief::WagonFloor:
			return "wagon-floor";
		case Relief::WagonSide:
			return "wagon-side";
		case Relief::WagonEnd:
			return "wagon-end";
		case Relief::WagonRoof:
			return "wagon-roof";
		case Relief::Step:
			return "step";
		case Relief::Stairwell:
			return "stairwell";
		case Relief::Ladder:
			return "ladder";
		case Relief::Table:
			return "table";
		case Relief::Desk:
			return "desk";
		case Relief::Seat:
			return "seat";
		case Relief::Picture:
			return "picture";
		case Relief::Harp:
			return "harp";
		case Relief::ParrotStand:
			return "parrot-stand";
		case Relief::StandingTrophy:
			return "standing-trophy";
		case Relief::TrophySouth:
			return "trophy-south";
		case Relief::TrophyEast:
			return "trophy-east";
		case Relief::Cannon:
			return "cannon";
		case Relief::Cannonball:
			return "cannonball";
		case Relief::Fixture:
			return "fixture";
		case Relief::Vessel:
			return "vessel";
		case Relief::Backpack:
			return "backpack";
		case Relief::Bag:
			return "bag";
		case Relief::Basket:
			return "basket";
		case Relief::Bucket:
			return "bucket";
		case Relief::WateringCan:
			return "watering-can";
		case Relief::Cauldron:
			return "cauldron";
		case Relief::Keg:
			return "keg";
		case Relief::Cask:
			return "cask";
		case Relief::WineTub:
			return "wine-tub";
		case Relief::WinePress:
			return "wine-press";
		case Relief::Dish:
			return "dish";
		case Relief::Paper:
			return "paper";
		case Relief::Utensil:
			return "utensil";
		case Relief::Food:
			return "food";
		case Relief::Dough:
			return "dough";
		case Relief::Meal:
			return "meal";
		case Relief::DeskItem:
			return "deskitem";
		case Relief::Shelf:
			return "shelf";
		case Relief::Book:
			return "book";
		case Relief::WheatSack:
			return "wheat-sack";
		case Relief::Hay:
			return "hay";
		case Relief::Loom:
			return "loom";
		case Relief::SpinningWheel:
			return "spinning-wheel";
		case Relief::Harpsichord:
			return "harpsichord";
		case Relief::Xylophone:
			return "xylophone";
		case Relief::InstrumentStand:
			return "instrument-stand";
		case Relief::WinchDrum:
			return "winch-drum";
		case Relief::Chest:
			return "chest";
		case Relief::Rug:
			return "rug";
		case Relief::Carpet:
			return "carpet";
		case Relief::Curtain:
			return "curtain";
		case Relief::Banner:
			return "banner";
		case Relief::Tapestry:
			return "tapestry";
		case Relief::BridgeRail:
			return "bridge-rail";
		case Relief::Bed:
			return "bed";
		case Relief::Quilt:
			return "quilt";
		case Relief::Futon:
			return "futon";
		case Relief::Tombstone:
			return "tombstone";
		case Relief::Serpent:
			return "serpent";
		case Relief::Shattered:
			return "shattered";
		case Relief::Spout:
			return "spout";
		case Relief::Trough:
			return "trough";
		case Relief::StoneBasin:
			return "stonebasin";
		case Relief::Pedestal:
			return "pedestal";
		case Relief::Statue:
			return "statue";
		case Relief::Altar:
			return "altar";
		case Relief::Plinth:
			return "plinth";
		case Relief::Door:
			return "door";
		case Relief::Wall:
			return "wall";
		case Relief::Fortress:
			return "fortress";
		case Relief::Window:
			return "window";
		case Relief::Shutter:
			return "shutter";
		case Relief::Fence:
			return "fence";
		case Relief::Crate:
			return "crate";
		case Relief::Barrel:
			return "barrel";
		case Relief::Pillar:
			return "pillar";
		case Relief::Marble:
			return "marble";
		case Relief::GoldScatter:
			return "gold-scatter";
		case Relief::Ash:
			return "ash";
		case Relief::Debris:
			return "debris";
		case Relief::Skull:
			return "giant-skull";
		case Relief::Bone:
			return "giant-bone";
		case Relief::Boulder:
			return "boulder";
		case Relief::BareTree:
			return "bare-tree";
		case Relief::Sapling:
			return "sapling";
		case Relief::Fallen:
			return "fallen";
		case Relief::Stump:
			return "stump";
		case Relief::Briar:
			return "briar";
		case Relief::Topiary:
			return "topiary";
		case Relief::Telescope:
			return "telescope";
		case Relief::Basin:
			return "fountain";
		case Relief::BridgeFigure:
			return "bridge-figure";
		case Relief::Fern:
			return "fern";
		case Relief::CaveRock:
			return "cave-rock";
		case Relief::StandingStone:
			return "standing-stone";
		case Relief::Crop:
			return "crop";
		case Relief::Blades:
			return "grass-blades";
		case Relief::Cactus:
			return "cactus";
		case Relief::LeafyPlant:
			return "leafy-plant";
		case Relief::Mushroom:
			return "mushroom";
		case Relief::Pumpkin:
			return "pumpkin";
		case Relief::Shrub:
			return "shrub";
		case Relief::Well:
			return "well";
		case Relief::Souls:
			return "souls";
		case Relief::Firepit:
			return "firepit";
		case Relief::Winch:
			return "winch";
		case Relief::Throne:
			return "throne";
		case Relief::Arm:
			return "armrest";
		default:
			return nullptr;
		}
	}

	// Black Gate 619. Each painted frond has its own rib, rising from
	// the root, arching outwards and curling down at the tip. Coordinates
	// are in the original frame, before the game's diagonal reflection.
	struct FernPoint {
		float x, y, z;
	};

	inline float fern_height(int frame, float x, float y) {
		// The front and rear fans cross in the sprite. Blend near the fork
		// and let the narrow leaflets droop away from their nearest midrib.
		constexpr static FernPoint ribs[3][3][5] = {
				{{{52, 55, 1}, {34, 42, 13}, {22, 27, 24}, {18, 12, 30}, {22, 3, 27}},
				 {{52, 55, 1}, {45, 42, 10}, {45, 32, 17}, {49, 24, 20}, {55, 18, 17}},
				 {{52, 55, 1}, {34, 47, 10}, {21, 44, 14}, {9, 46, 12}, {2, 52, 6}}  },
				{ {{61, 59, 0}, {43, 38, 15}, {40, 20, 26}, {46, 5, 31}, {57, 3, 26}},
				 {{61, 59, 0}, {42, 39, 14}, {24, 30, 22}, {10, 29, 20}, {2, 36, 13}},
				 {{61, 59, 0}, {43, 41, 12}, {30, 42, 15}, {18, 45, 13}, {10, 52, 7}}},
				{{{60, 59, 0}, {46, 43, 13}, {40, 24, 25}, {43, 10, 31}, {53, 3, 27}},
				 {{60, 59, 0}, {42, 39, 15}, {26, 29, 23}, {10, 25, 22}, {2, 32, 15}},
				 {{60, 59, 0}, {44, 46, 10}, {26, 46, 14}, {12, 50, 12}, {3, 57, 6}} }
        };
		float total = 0, weights = 0;
		for (const auto& rib : ribs[frame]) {
			float nearest = 1.e6f, z = 0;
			for (int i = 1; i < 5; i++) {
				const auto& a  = rib[i - 1];
				const auto& b  = rib[i];
				const float dx = b.x - a.x, dy = b.y - a.y;
				const float t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
				const float u = x - a.x - t * dx, v = y - a.y - t * dy;
				const float d2 = u * u + v * v;
				if (d2 < nearest) {
					nearest = d2;
					z       = a.z + t * (b.z - a.z);
				}
			}
			const float k = 1.f / (12.f + nearest);
			// Long leaflets curl towards the soil without collapsing into
			// it. Their stem height limits how much they can droop.
			const float fall = .056f * nearest;
			total += k * k * z * z / std::max(.01f, z + fall);
			weights += k * k;
		}
		return total / weights;
	}

	// Knight's Bridge, Black Gate 194. Both statues stand on the same
	// carved plinth. The sword is upright in the art, the spear diagonal.
	// Work in the unreflected frame so reflected poses get identical relief.
	inline float bridge_height(float x, float y, bool winged, float roundness, float tone) {
		auto dome = [&](float cx, float cy, float rx, float ry) {
			const float u = (x - cx) / rx, v = (y - cy) / ry;
			return std::sqrt(std::max(0.f, 1.f - u * u - v * v));
		};
		const float detail = .85f * (tone - .35f);
		const float left   = winged ? 28.f : 12.f;
		const float u      = x - left;
		if (u >= 0 && y >= 38.f) {
			// The upper slab ends at (16,52). Two narrow mouldings descend
			// along the painted front and right faces to a shared ground line.
			const float rim = std::max(u - 16.f, y - 52.f);
			if (rim > 0.f) {
				constexpr float steps[] = {5.f, 4.2f, 3.3f, 2.4f, 1.1f, 0.f};
				return steps[std::min(5, int(rim))];
			}
			// Curved shins running into the slab, with a second, rear foot.
			const float shin  = dome(left + 11.f + .68f * (y - 47.f), 39.f, 4.1f, 12.5f);
			const float heel  = dome(left + 1.5f, 38.f, 4.3f, 4.5f);
			const float front = shin * (1.8f + .47f * (51.f - y));
			const float rear  = heel * (8.7f - .65f * (y - 38.f));
			return 5.f + std::max(front, rear) + detail * .35f;
		}
		if (!winged) {
			// Blade, crossguard, gauntlet and the arm holding the sword.
			if (y <= 20.f && x >= 17.f) {
				return 39.f - .87f * y + .75f * std::max(0.f, 1.f - std::abs(x - 20.5f) * .65f);
			}
			const float arm  = std::clamp((x - 13.f) / 6.f, 0.f, 1.f);
			const float body = 5.f + .44f * (66.f - x - y) + .20f * (47.f - y);
			const float lift = body + arm * std::max(0.f, 22.f - .68f * (y - 20.f) - body);
			return lift + 2.6f * dome(4.f, 24.f, 4.7f, 4.6f) + 1.9f * roundness + detail;
		}
		// The full length of the shaft passes through the raised hand.
		const float shaft = x - y - 16.f;
		if (std::abs(shaft) <= 2.5f && (y < 14.f || x >= 36.f)) {
			return 39.f - .84f * y + .6f * roundness;
		}
		// The far wing droops to a point. Ribbing and the nearer folded
		// wing give it a curved surface while keeping the open gaps intact.
		const float body = 5.f + .38f * (82.f - x - y) + .16f * (47.f - y);
		const float wing = 30.f - .62f * (y - 17.f) - .065f * (x - 6.f) * (x - 6.f);
		const float fold = std::clamp((15.f - x) / 7.f, 0.f, 1.f);
		const float lift = body + (wing - body) * fold;
		return lift + 2.8f * dome(15.f, 19.f, 5.2f, 4.5f) + 1.7f * dome(21.f, 25.f, 3.5f, 12.f) + 1.8f * roundness + detail;
	}

	// A vertical thread runs down the projected diagonal. In the cloth's
	// own plane it stays at the same across coordinate. The two orientations
	// of each hanging (including reflected frames) swap screen axes.
	inline float cloth_height(
			Relief kind, int frame, int x, int y, int w, int h, int nominal, float thickness, float embroidery) {
		const float row = w > h ? y : x;
		const float across = (w > h ? x - y : y - x) - .5f * std::abs(w - h);
		const float span = std::max(1, std::min(w, h) - 1);
		const float drop = row / span;
		const float hanging = std::min(span, nominal + 2.f) * (1.f - drop);
		const bool curtain = kind == Relief::Curtain;
		const bool banner = kind == Relief::Banner;
		// In the open frames the two panels gather at their outer edges.
		// Draw the folds towards the tiebacks and let them fan out below.
		const float gather = curtain && !(frame & 1) ? std::max(0.f, 1.f - std::abs(drop - .53f) * 2.f) : 0.f;
		const float thread = across - std::copysign(3.f * gather, across);
		const float pitch = curtain ? .80f : banner ? .32f : .45f;
		const float phase = pitch * thread + drop * .35f;
		const float depth = curtain ? 1.55f : banner ? .95f : .58f;
		const float folds = depth * (.65f * std::cos(phase) + .35f * std::cos(phase * 1.75f));
		const float trim = (banner ? 1.15f : .72f) * embroidery;
		const float roll = .42f * std::clamp(thickness, 0.f, 1.f);
		const float weight = std::min(1.f, drop * 5.f);
		return hanging + roll + trim + weight * (folds + .45f);
	}

	// Build once per animation frame. Work in the same one-pixel transparent
	// border as CreatureDepth. Density spans gaps between individual twigs
	// or grains. Local albedo is measured before lighting or weather.
	inline void scenery_depth(
			const uint8* pixels, int stride, int w, int h, int left, int above, Relief kind, int frame, const uint8* palette,
			const std::vector<float>& d, std::vector<float>& z, int nominal) {
		const int          pitch = w + 2;
		std::vector<float> mass(d.size()), tone(d.size()), tmp(d.size());
		auto               luminance = [&](int x, int y) {
			if (!palette) {
				return .45f;
			}
			const auto* c = palette + 3 * pixels[y * stride + x];
			return (.30f * c[0] + .59f * c[1] + .11f * c[2]) / 255.f;
		};
		int foot = 0, tip = w + h;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				foot    = std::max(foot, x + y);
				tip     = std::min(tip, x + y);
				mass[p] = 1;
				tone[p] = luminance(x, y);
			}
		}
		auto blur = [&](std::vector<float>& a, int count) {
			for (int i = 0; i < count; ++i) {
				for (int y = 1; y <= h; ++y) {
					for (int x = 1; x <= w; ++x) {
						const int p = y * pitch + x;
						tmp[p]      = .25f * (a[p - 1] + 2 * a[p] + a[p + 1]);
					}
				}
				for (int y = 1; y <= h; ++y) {
					for (int x = 1; x <= w; ++x) {
						const int p = y * pitch + x;
						a[p]        = .25f * (tmp[p - pitch] + 2 * tmp[p] + tmp[p + pitch]);
					}
				}
			}
		};
		const int passes = kind == Relief::Boulder ? 5 : 3;
		blur(mass, passes);
		blur(tone, passes);
		const float crest  = kind == Relief::GoldScatter ? std::max(.52f, *std::max_element(mass.begin(), mass.end())) : 1.f;
		auto        smooth = d;
		blur(smooth, kind == Relief::Boulder ? 7 : 2);
		const float radius = std::max(1.f, *std::max_element(smooth.begin(), smooth.end()));
		auto        unit   = [](float x) {
			return std::clamp(x, 0.f, 1.f);
		};
		auto ease = [&](float x) {
			x = unit(x);
			return x * x * (3 - 2 * x);
		};
		const int   root      = std::min(foot, left + above);
		const float span      = std::max(1, root - tip);
		const bool  reflected = (frame & 32) != 0;
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int p = (y + 1) * pitch + x + 1;
				if (!d[p]) {
					continue;
				}
				const float u = reflected ? y : x, v = reflected ? x : y;
				const int   width = reflected ? h : w, rows = reflected ? w : h;
				const float body   = mass[p];
				const float light  = tone[p] / std::max(.01f, body);
				const float along  = std::max(0.f, .5f * (root - x - y));
				const float taper  = unit(along / 5.f);
				const float thick  = std::max(0.f, smooth[p] - .45f);
				const float branch = 1.f - std::exp(-.38f * thick);
				float       value  = 0;
				switch (kind) {
				case Relief::Curtain:
				case Relief::Banner:
				case Relief::Tapestry:
					value = cloth_height(kind, frame, x, y, w, h, nominal, thick, luminance(x, y) - light);
					break;
				case Relief::Bed:
				case Relief::Quilt:
				case Relief::Futon: {
					// Orient the long axis from the head to the foot, including
					// reflected frames. The mattress and spread are separate art.
					const float length = std::max(w, h), breadth = std::min(w, h);
					const float a = w > h ? x : y, b = w > h ? y : x;
					const int f = frame & 31;
					const float weave = luminance(x, y) - light;
					if (kind == Relief::Futon || f == 2) {
						value = (.5f + 1.4f * branch + .8f * weave) * ease(along / 2.f);
						break;
					}
					// Fold the hanging sides down past the mattress edge.
					const float edge = std::min(length - 1 - a, breadth - 1 - b);
					const float drop = ease(edge / 6.f);
					if (kind == Relief::Quilt) {
						// Spreads already start one lift above the bed. The
						// rumpled frames drape over the sleeping figure.
						const bool rumpled = length < 38.f;
						const float fold = rumpled ? 2.1f : 1.1f;
						value = .45f + (rumpled ? 2.4f : 1.05f) * branch + 1.4f * weave;
						value += fold * (light - .3f) + .75f * ease((9.f - a) / 3.f);
					} else {
						value = 3.2f + 1.15f * branch + 1.25f * weave;
					}
					if (kind == Relief::Bed && f == 0) {
						// Two separate cushioned pillows on the bare mattress.
						const float dx = (a - 4.5f) / 5.f;
						const float dy = (b - (b < 12.f ? 5.5f : 17.5f)) / 6.f;
						value += 2.6f * ease(1.f - dx * dx - dy * dy);
					}
					value *= drop;
					break;
				}
				case Relief::Tombstone: {
					// Project up from the base. The last two markers are open
					// ankhs with thin, rounded struts instead of stone slabs.
					const float rise = std::min(width - 1 - u, rows - 1 - v);
					const bool ankh = (frame & 31) >= 3;
					const float top = ankh ? 14.f : (frame & 31) == 0 ? 5.f : 10.f;
					const float carving = (ankh ? .7f : 1.8f) * (luminance(x, y) - light);
					value = (std::min(top, rise) + 1.1f * branch + carving) * unit(rise);
					break;
				}
				case Relief::Serpent:
				case Relief::Shattered:
				case Relief::Statue: {
					// Follow the local cross-section of each limb, wing or
					// coil. A broad torso projects farther than a thin sword.
					const float extent = std::max(.5f, .5f * span);
					const float height = std::min(.94f * extent, .64f * extent + .35f * nominal);
					const float t = unit(along / extent);
					const float section = std::sqrt(unit(thick / radius));
					const float bulge = std::min(10.f, .30f * height) * (section - .26f);
					const float carving = 1.65f * (light - .4f) + 1.65f * (luminance(x, y) - light);
					const float contact = std::min(along, rows - 1.f - v);
					float body_z = height * (.72f * t + .28f * ease(t)) + bulge + carving;
					if (kind == Relief::Serpent || kind == Relief::Shattered) {
						// The coils are supported at the far end. The head
						// projects out over the plinth, clear of the floor.
						const float neck = 1.f - ease(u / width);
						body_z = height * (.54f * t + .46f * (1.f - v / rows)) + bulge + carving + 4.f * neck;
						if (kind == Relief::Shattered) {
							// The last frames are rubble lying on the floor.
							const float collapse = ease(((frame & 31) - 1.f) / 5.f);
							body_z += collapse * (1.f + 5.f * section + .55f * carving - body_z);
						}
					}
					value = ease(contact / 3.f) * body_z;
					break;
				}
				case Relief::Pedestal: {
					const float side = std::min(left - x, above - y);
					const float inset = unit((side - 1.f) / 2.f) * unit((nominal - side - 1.f) / 2.f);
					value = std::min(side, float(nominal)) - 1.1f * inset + .75f * (branch - .55f)
							+ 1.4f * (luminance(x, y) - light);
					break;
				}
				case Relief::Spout: {
					// Serpent Isle paints the arc in the sprite. Its last
					// six frames contain only splash rings on the water.
					const int f = frame & 31;
					const float run = f < 6 ? u : width - 1 - u;
					const float arc = unit((run - 17.f) / 17.f);
					const float stream = nominal * (1.f - arc) + 16.f * arc * (1.f - arc);
					value = f >= 12 ? .75f : run > 17.f ? stream : nominal * branch + .6f * light;
					break;
				}
				case Relief::Trough: {
					const float across = width > rows ? v : u;
					const float deep = std::min(width, rows);
					const float side = std::min(left - x, above - y);
					const float margin = std::min({u, v, side - nominal, across - (deep - 26.f)});
					const float bowl = unit((margin - 2.f) / 2.f);
					value = std::min(float(nominal), side) + .8f * branch - 1.65f * bowl + .85f * (luminance(x, y) - light);
					// In the filled frames the falling stream extends above the rim.
					value += std::max(0.f, deep - 27.f - across);
					break;
				}
				case Relief::Altar:
				case Relief::Plinth: {
					// A level slab with a proud lip, a recessed apron and a
					// second ledge at the foot. Keep offerings on a flat top.
					const float side = std::min(width - 1 - u, rows - 1 - v);
					const float rim = kind == Relief::Altar ? 6.f : 12.f;
					const float ledge = .85f * unit(1.f - std::abs(side - rim)) + .55f * unit(1.f - std::abs(side - 2.f));
					const float apron = .6f * ease((rim - side) / 2.f);
					value = nominal * unit(side / rim) + ledge - apron + 1.5f * (luminance(x, y) - light);
					break;
				}
				case Relief::Topiary:
					value = hedge_height(frame & 31, u, v, branch, light, along);
					break;
				case Relief::Telescope:
					value = telescope_height(u, v, along, light);
					break;
				case Relief::Basin:
				case Relief::StoneBasin: {
					const int ink = pixels[y * stride + x];
					const bool water = kind == Relief::Basin && basin_water(ink);
					value = basin_height(water, x, y, pixels, stride, w, h, light, luminance(x, y));
					break;
				}
				case Relief::BridgeFigure:
					value = bridge_height(u, v, (frame & 31) == 1, branch, light);
					break;
				case Relief::GoldScatter: {
					// Dense clumps rise together. Leave loose grains low and
					// round the edges back down to the local terrain.
					const float size  = float(frame & 3);
					const float mound = ease((body - .12f) / (crest - .12f));
					const float facet = luminance(x, y) - light;
					const float base  = (2.6f + size) * mound + body * (.6f + 1.6f * facet);
					value             = base * (.35f + .65f * unit(along / 1.6f));
					break;
				}
				case Relief::Ash:
					// Sparse ash settles close to its support even at a nonzero lift.
					value = 2.2f * body * body + .48f * light * body;
					break;
				case Relief::Debris:
					// Seat a broken chunk on its lowest painted point.
					value = std::min(.5f * (foot - x - y), body * (.75f + 4.f * light) + 2.5f * branch);
					break;
				case Relief::Boulder: {
					// Rounded shoulders, with the original cracks breaking up the
					// crown. Fade to zero along the stone's actual silhouette.
					float       a     = unit((smooth[p] - .62f) / radius);
					const float dome  = a * (1.93f - .93f * a);
					const float peak  = std::clamp(.94f * radius + 1.5f, 3.f, 23.f);
					const float crack = std::clamp(luminance(x, y) - light, -.4f, .3f);
					value             = dome * peak + unit(2 * a) * (3.7f * crack + 3.4f * (light - .45f));
					break;
				}
				case Relief::Skull: {
					// Frame 0 is frontal. The other skulls are three-quarter
					// views. Carve the cavities into the rounded bone, leaving
					// the thin teeth and jaw closer to the ground.
					const bool  frontal = (frame & 31) == 0;
					const float X = u / std::max(1, width - 1), Y = v / std::max(1, rows - 1);
					auto        mound = [&](float cx, float cy, float rx, float ry) {
						const float a = (X - cx) / rx, b = (Y - cy) / ry;
						return ease(1.f - a * a - b * b);
					};
					const float vault  = mound(.52f, .34f, .62f, .60f);
					const float jaw    = mound(frontal ? .44f : .60f, .78f, .52f, .31f);
					const float ridge  = frontal ? mound(.46f, .48f, .10f, .34f) : mound(.34f, .40f, .13f, .34f);
					const float socket = frontal ? mound(.27f, .53f, .13f, .095f) + mound(.68f, .53f, .14f, .10f)
												 : mound(.45f, .55f, .15f, .12f) + mound(.73f, .42f, .10f, .10f);
					const float cavity = frontal ? mound(.45f, .67f, .12f, .09f) : mound(.54f, .85f, .15f, .12f);
					const float edge   = unit((smooth[p] - .45f) / 4.5f);
					const float detail = 7.f * (light - .40f) + 2.f * (luminance(x, y) - light);
					value = edge * (3.f + 15.f * vault + 6.f * jaw + 3.f * ridge - 9.f * socket - 6.f * cavity + detail);
					break;
				}
				case Relief::Bone:
					value = unit(thick / 3.f) * (1.f + 10.f * branch + 4.f * (light - .4f));
					break;
				case Relief::BareTree:
					// The trunk rises diagonally. Round each limb on its own,
					// without fitting a leafy crown across the open space.
					value = .93f * along + taper * (3.7f * branch + .85f * (light - .4f));
					break;
				case Relief::Sapling: {
					// The last few pixels are grass, soil or snow painted around
					// the trunk. Keep them on the tile, then raise the thin limbs
					// nearly one unit per diagonal pixel, even at their tips.
					const float stem = std::max(0.f, along - 2.5f);
					value            = ease(stem / 3.f) * (.92f * stem + 1.6f * branch + .5f * (light - .4f));
					break;
				}
				case Relief::Fallen:
					value = std::min(10.f, 1.35f * thick) + .9f * body;
					break;
				case Relief::Stump:
					value = std::min(9.f, .43f * along) * body + 3.1f * branch;
					break;
				case Relief::Briar:
					value = unit(2.f * along / span) * std::min(12.f, .17f * span) + taper * (3.f * branch + 2.4f * body);
					break;
				case Relief::Fern: {
					const int f = frame & 31;
					// The fourth frame is woody, with tufts at the branch ends.
					// Keep the base of the stem in contact with the soil.
					const float crown = f < 3 ? fern_height(f, u, v) : .59f * along + 3.f * branch;
					const float roll  = 1.5f * branch + 1.6f * (light - .3f) + .65f * (luminance(x, y) - light);
					value             = std::min(.95f * along, crown + taper * roll) * ease(along / 4.f);
					break;
				}
				case Relief::Shrub:
					// A row of three clipped bushes has three low crowns.
					if ((frame & 31) == 6) {
						value = std::min(13.f, 1.25f * thick + 2.f * body);
						break;
					}
					// Only the two clipped forms with visible stems stand tall.
					value = ((frame & 31) % 3 == 0 ? .56f : .76f) * along
							+ taper * (4.5f * branch + 3.f * body + 1.6f * (light - .4f));
					break;
				case Relief::Well:
				case Relief::Firepit:
				case Relief::Souls: {
					// The basin is offset toward the rear. Follow its circular
					// lip, then project the outside wall down the (+1,+1) axis.
					const bool  souls = kind == Relief::Souls;
					const bool  fire  = kind == Relief::Firepit;
					const float dx    = u - (fire ? 18.f : souls ? 20.5f : 17.f);
					const float dy    = v - (fire ? 18.f : souls ? 20.f : 16.f);
					const float r     = std::sqrt(dx * dx + dy * dy);
					const float side = .707107f * (dx - dy), front = .707107f * (dx + dy);
					const float outer = fire ? 17.5f : souls ? 19.5f : 15.5f;
					const float inner = fire ? 8.f : souls ? 10.3f : 10.8f;
					const float rim   = std::sqrt(std::max(0.f, outer * outer - side * side));
					const float lip   = souls ? 9.5f : 8.5f;
					const float pit   = fire ? 3.f : souls && (frame & 31) == 1 ? 2.f : .15f;
					const float ring  = ease((r - inner + 1.6f) / 3.2f);
					const float wear  = (souls || fire) ? 2.6f * (light - .35f) : .8f * (light - .5f);
					value             = pit + (lip - pit + wear) * ring - .75f * std::max(0.f, front - rim);
					// BG repeats the four states with a chain on the front.
					const int state = frame & 3;
					if (fire && state && r < inner) {
						// Keep the stone lip fixed as the coals flare up.
						const float heat = 1.f - r * r / (inner * inner);
						const float flame = state == 1 ? 6.5f : 12.f;
						value = std::max(value, pit + heat * (flame + 3.f * (luminance(x, y) - .4f)));
					}
					// The long tips are painted over the back of the ring.
					// Lift only hot ink there, leaving the grey stones and
					// the chain at exactly the cold pit's height.
					if (fire && state && palette && front < 2.f && std::abs(side) < 10.f) {
						const auto* c = palette + 3 * pixels[y * stride + x];
						if (c[0] > 132 && c[0] + 8 >= c[1] && (c[0] > c[2] + 55 || (c[0] > 230 && c[2] <= c[1] + 8))) {
							const float core = unit(1.f - side * side / 100.f);
							const float lift = state == 1 ? 5.f : 9.f;
							value = std::max(value, lift - .68f * front + core * (3.f + c[1] / 65.f));
						}
					}
					if (r > outer + 1.f) {
						value *= unit((outer + 13.f - r) / 6.f);
					}
					break;
				}
				case Relief::Winch: {
					// The separate timber assembly starts two lifts above the
					// ground. Its animated bucket moves down beneath the beam.
					const float row  = v - (reflected ? left : above) + 17.f;
					const float axle = std::max(0.f, 13.f - .92f * std::max(0.f, row - 3.f));
					value            = axle + .85f * branch;
					break;
				}
				case Relief::Throne:
				case Relief::Arm: {
					// Two adjacent sprites share a seat plane. Keep the carved
					// crest high, the cushion level and the front apron low.
					const float front = rows - 8.f;
					const float seat  = std::clamp(front - v + 6.f, 0.f, 8.f);
					const float back
							= kind == Relief::Arm ? .40f * std::max(0.f, front - v) : .88f * std::max(0.f, front - 10.f - v);
					const float rail
							= kind == Relief::Throne ? 3.4f * ease((width * .72f - u) / 4.f) * ease((front - v) / 7.f) : 0.f;
					value = seat + std::max(back, rail) + .7f * (light - .4f);
					break;
				}
				default:
					break;
				}
				z[p] = std::max(0.f, value);
			}
		}
	}
}    // namespace relit
