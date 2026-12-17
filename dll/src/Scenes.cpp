// GET /api/scenes: every OStim scene the game has, from the scene JSON files under Data/SKSE/Plugins/OStim/scenes/
// (MO2's VFS merges every enabled mod's, so a plain walk of the game's Data folder sees them all). The scene id is the
// file stem. Read once on a background thread started right after kDataLoaded (Preload; ~2 s for thousands of files,
// so never on the game thread), or by the first caller of All() if that comes first, then cached. A file that does not parse is skipped and
// logged. Shape (spec/web-api.md; the mock is the Studio app's server.rs mock_scenes):
//   [{ id, name, pack, actors: [{ intendedSex, type, dominant (only when tagged) }], navigations: [destination ids], destination, furniture, length, speeds }]
// type: the slot's actor type as OStim reads it (lower case; "npc" when the file names none).
// name: OStim's localized name (its scene table, through the API) when OStim knows the scene, else the file's "name"
// without the leading '$'. pack: the scene file's "modpack", else the top-level folder under scenes/ (null for a file directly in scenes/).
// speeds: the number of speeds. No tags or actions.
//
// Actor types (docs/versions.md section 3): OStim's "actor properties" files, Data/SKSE/Plugins/OStim/actor properties/*.json
// (ActorProperties/ActorPropertyTable.cpp): each names a perk (`condition` {mod, formid}) whose conditions OStim runs on
// the actor, and maybe a `type` (lower-cased). The entries are sorted by the perk's level (BGSPerk data.level), highest
// first, stable (file order on ties); the first whose perk conditions are true gives the type; none: "" (OStim's
// fallback). Base OStim's OStimNPC.json gives "npc". Read once on a background thread (PreloadActorTypes, kDataLoaded),
// or by the first caller. GET /api/actor-types: the distinct types, plus "npc".
#include "Settings.h"
#include "Scene.h"
#include "Scenes.h"
#include "PoseClass.h"
#include "Text.h"

#include <array>

namespace OSV::Scenes
{
	namespace
	{
		std::mutex g_lock;
		bool       g_loaded = false;
		std::atomic<bool> g_ready{ false };   // g_list is complete
		json       g_list = json::array();
		std::unordered_map<std::string, std::size_t> g_sceneIndices;
		std::unordered_map<std::string, std::vector<std::string>> g_slotTypes;   // lower-case scene id -> its slots' types
		struct SceneSlot
		{
			char sex;
			std::set<std::string> requirements;
		};
		std::unordered_map<std::string, std::vector<SceneSlot>> g_sceneSlots;
		std::unordered_map<std::string, PoseClass::Pose> g_pose;              // lower-case scene id -> the pose class its actors' tags give
		std::unordered_map<std::string, std::string> g_furniture;              // lower-case scene id -> furniture type, lower case ("" = none)
		std::unordered_map<std::string, std::string> g_superType;              // furniture type -> its supertype (OStim "furniture types" files)

		using Text::Lower;

		json StrOrNull(const json& a_j, const char* a_key)
		{
			const auto it = a_j.find(a_key);
			return it != a_j.end() && it->is_string() && !it->get<std::string>().empty() ? *it : json(nullptr);
		}

		std::string U8(const std::filesystem::path& a_p)
		{
			const auto u = a_p.u8string();
			return std::string(u.begin(), u.end());
		}

		bool ReadFile(const std::filesystem::path& a_path, std::string& a_out)
		{
			std::ifstream in(a_path, std::ios::binary);
			if (!in) return false;
			a_out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
			return true;
		}

		json Entry(const std::string& a_id, const json& a_pack, const json& a_j)
		{
			std::string name = Scene::SceneName(a_id);
			if (name.empty()) {
				name = a_j.contains("name") && a_j["name"].is_string() ? a_j["name"].get<std::string>() : a_id;
				if (name.starts_with('$')) name.erase(0, 1);
			}
			json actors = json::array();
			if (const auto it = a_j.find("actors"); it != a_j.end() && it->is_array())
				for (const auto& a : *it) {
					// OStim: loadLowerString(actor, condition.type, "type"); the condition's default is "npc"
					std::string type = "npc";
					if (a.is_object() && a.contains("type") && a["type"].is_string()) type = Lower(a["type"].get<std::string>());
					json o = { { "intendedSex", a.is_object() ? StrOrNull(a, "intendedSex") : json(nullptr) }, { "type", type } };
					// the slot is tagged "dominant" (OStim's actor tag; the dom/sub roles of a pairing use it)
					if (a.is_object() && a.contains("tags") && a["tags"].is_array())
						for (const auto& t : a["tags"])
							if (t.is_string() && Lower(t.get<std::string>()) == "dominant") o["dominant"] = true;
					// the slot's actor requirements (OStim: consumeLowerStringList "requirements"): shown in the Studio
					if (a.is_object() && a.contains("requirements") && a["requirements"].is_array()) {
						json req = json::array();
						for (const auto& r : a["requirements"])
							if (r.is_string()) req.push_back(Lower(r.get<std::string>()));
						if (!req.empty()) o["requirements"] = std::move(req);
					}
					actors.push_back(std::move(o));
				}
			json navs = json::array();
			if (const auto it = a_j.find("navigations"); it != a_j.end() && it->is_array())
				for (const auto& n : *it)
					if (n.is_object() && n.contains("destination") && n["destination"].is_string()) navs.push_back(n["destination"]);
			const auto len = a_j.find("length");
			const auto speeds = a_j.find("speeds");
			json tags = json::array();
			if (const auto it = a_j.find("tags"); it != a_j.end() && it->is_array())
				for (const auto& tag : *it)
					if (tag.is_string()) tags.push_back(Lower(tag.get<std::string>()));
			return {
				{ "id", a_id },
				{ "name", name },
				{ "pack", a_j.contains("modpack") && a_j["modpack"].is_string() ? a_j["modpack"] : a_pack },
				{ "actors", std::move(actors) },
				{ "navigations", std::move(navs) },
				{ "tags", std::move(tags) },
				{ "noRandomSelection", a_j.contains("noRandomSelection") && a_j["noRandomSelection"] == true },
				{ "destination", StrOrNull(a_j, "destination") },
				{ "furniture", StrOrNull(a_j, "furniture") },
				{ "length", len != a_j.end() && len->is_number() ? len->get<double>() : 0.0 },
				{ "speeds", speeds != a_j.end() && speeds->is_array() ? speeds->size() : 0 },
			};
		}

		// OStim merges each action and its action tags into the requirements of
		// the actor, target and performer occupying the corresponding slots.
		constexpr std::array kRoles{ "actor", "target", "performer" };
		using RoleRequirements = std::array<std::set<std::string>, kRoles.size()>;
		using ActionRequirements = std::unordered_map<std::string, RoleRequirements>;

		void AddRequirements(std::set<std::string>& a_out, const json& a_list)
		{
			if (a_list.is_array())
				for (const auto& item : a_list) if (item.is_string()) a_out.insert(Lower(item.get<std::string>()));
		}

		ActionRequirements LoadActionRequirements(const std::filesystem::path& a_root, const char* a_folder,
			const ActionRequirements* a_tags = nullptr)
		{
			ActionRequirements out;
			std::error_code ec;
			std::string text;
			for (const auto& e : std::filesystem::directory_iterator(a_root / a_folder, ec)) {
				const auto& p = e.path();
				if (Lower(U8(p.extension())) != ".json" || !ReadFile(p, text)) continue;
				const auto j = json::parse(text, nullptr, false);
				if (!j.is_object()) continue;
				RoleRequirements roles;
				for (std::size_t i = 0; i < kRoles.size(); ++i) {
					const auto r = j.find(kRoles[i]);
					if (r != j.end() && r->is_object()) AddRequirements(roles[i], r->value("requirements", json()));
				}
				const auto id = Lower(U8(p.stem()));
				if (!a_tags) {
					auto inverted = roles;
					std::swap(inverted[0], inverted[1]);
					out["-" + id] = std::move(inverted);
				} else {
					const auto tags = j.value("tags", json::array());
					if (tags.is_array()) for (const auto& name : tags) {
						if (!name.is_string()) continue;
						const auto it = a_tags->find(Lower(name.get<std::string>()));
						if (it == a_tags->end()) continue;
						for (std::size_t i = 0; i < kRoles.size(); ++i)
							roles[i].insert(it->second[i].begin(), it->second[i].end());
					}
					const auto aliases = j.value("aliases", json::array());
					if (aliases.is_array()) for (const auto& alias : aliases)
						if (alias.is_string()) out[Lower(alias.get<std::string>())] = roles;
				}
				out[id] = std::move(roles);
			}
			return out;
		}

		std::vector<SceneSlot> SceneSlots(const json& a_actors, const json& a_actions, const ActionRequirements& a_requirements)
		{
			std::vector<SceneSlot> slots;
			for (const auto& actor : a_actors) {
				const auto sex = actor["intendedSex"].is_string() ? Lower(actor["intendedSex"].get<std::string>()) : "";
				auto& slot = slots.emplace_back(SceneSlot{ sex == "male" ? 'M' : sex == "female" ? 'F' : '*', {} });
				AddRequirements(slot.requirements, actor.value("requirements", json()));
			}
			if (a_actions.is_array()) for (const auto& action : a_actions) {
				if (!action.is_object() || !action.contains("type") || !action["type"].is_string()) continue;
				const auto def = a_requirements.find(Lower(action["type"].get<std::string>()));
				if (def == a_requirements.end()) continue;
				const auto actor = action.find("actor");
				const auto first = actor != action.end() && actor->is_number_integer() ? actor->get<int>() : 0;
				for (std::size_t i = 0; i < kRoles.size(); ++i) {
					const auto r = action.find(kRoles[i]);
					const auto slot = r != action.end() && r->is_number_integer() ? r->get<int>() : first;
					if (slot < 0 || static_cast<std::size_t>(slot) >= slots.size()) continue;
					const auto& reqs = def->second[i];
					slots[slot].requirements.insert(reqs.begin(), reqs.end());
				}
			}
			return slots;
		}

		void Load()
		{
			const auto t0 = std::chrono::steady_clock::now();
			const auto root = std::filesystem::path(GameRelative("Data/SKSE/Plugins/OStim/scenes"));
			std::error_code ec;
			if (!std::filesystem::is_directory(root, ec)) {
				logger::warn("scenes: {} not found (is OStim installed?)", U8(root));
				return;
			}
			const auto tags = LoadActionRequirements(root.parent_path(), "action tags");
			const auto actions = LoadActionRequirements(root.parent_path(), "actions", &tags);
			std::set<std::string> seen;   // lower-case ids
			std::size_t           bad = 0, dup = 0;
			std::string           text;
			auto it = std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec);
			for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
				const auto& e = *it;
				std::error_code fe;
				if (!e.is_regular_file(fe)) continue;
				const auto& p = e.path();
				auto ext = U8(p.extension());
				std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (ext != ".json") continue;
				const auto id = U8(p.stem());
				auto lower = id;
				std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (!seen.insert(lower).second) {
					if (++dup <= 20) logger::warn("scenes: {} again in {}; the first one is kept", id, U8(p));
					continue;
				}
				const auto rel = p.lexically_relative(root);
				json pack = nullptr;
				if (std::distance(rel.begin(), rel.end()) > 1) pack = U8(*rel.begin());
				if (!ReadFile(p, text)) {
					++bad;
					logger::warn("scenes: cannot read {}", U8(p));
					continue;
				}
				const auto j = json::parse(text, nullptr, false, true);   // no exceptions; comments allowed
				if (j.is_discarded() || !j.is_object()) {
					++bad;
					logger::warn("scenes: {} is not a JSON object; skipped", U8(p));
					continue;
				}
				try {
					auto entry = Entry(id, pack, j);
					g_sceneSlots[lower] = SceneSlots(entry["actors"], j.value("actions", json()), actions);
					auto& types = g_slotTypes[lower];
					for (const auto& a : entry["actors"]) types.push_back(a["type"].get<std::string>());
					{
						std::vector<std::vector<std::string>> actorTags;
						if (const auto at = j.find("actors"); at != j.end() && at->is_array())
							for (const auto& a : *at) {
								auto& list = actorTags.emplace_back();
								if (a.is_object() && a.contains("tags") && a["tags"].is_array())
									for (const auto& t : a["tags"])
										if (t.is_string()) list.push_back(Lower(t.get<std::string>()));
							}
						g_pose[lower] = PoseClass::Of(actorTags);
					}
					g_furniture[lower] = entry["furniture"].is_string() ? Lower(entry["furniture"].get<std::string>()) : std::string();
					g_sceneIndices[lower] = g_list.size();
					g_list.push_back(std::move(entry));
				} catch (const std::exception& ex) {
					++bad;
					logger::warn("scenes: {}: {}; skipped", U8(p), ex.what());
				}
			}
			if (ec) logger::warn("scenes: walking {} stopped: {}", U8(root), ec.message());
			// OStim's furniture types (FurnitureTable.cpp): file name = type id, "supertype" = its parent ("bed" -> "none",
			// "doublebed" -> "bed", "bench" -> "chair")
			const auto ftRoot = std::filesystem::path(GameRelative("Data/SKSE/Plugins/OStim/furniture types"));
			std::error_code fec;
			auto ft = std::filesystem::recursive_directory_iterator(ftRoot, std::filesystem::directory_options::skip_permission_denied, fec);
			for (; !fec && ft != std::filesystem::recursive_directory_iterator(); ft.increment(fec)) {
				std::error_code fe;
				if (!ft->is_regular_file(fe)) continue;
				const auto& p = ft->path();
				if (Lower(U8(p.extension())) != ".json" || !ReadFile(p, text)) continue;
				const auto j = json::parse(text, nullptr, false, true);
				if (j.is_object() && j.contains("supertype") && j["supertype"].is_string())
					g_superType[Lower(U8(p.stem()))] = Lower(j["supertype"].get<std::string>());
			}
			logger::info("scenes: {} furniture types with a supertype", g_superType.size());
			const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
			logger::info("scenes: {} scenes from {} ({} skipped, {} duplicate ids, {} ms)", g_list.size(), U8(root), bad, dup, ms);
		}
	}

	void Preload(std::function<void()> a_done)
	{
		std::thread([done = std::move(a_done)]() {
			All();
			if (done) done();
		}).detach();
	}

	bool Ready() { return g_ready.load(); }

	json All()
	{
		std::scoped_lock l(g_lock);
		if (!g_loaded) {
			g_loaded = true;
			try {
				Load();
			} catch (const std::exception& e) {
				logger::error("scenes: {}", e.what());
			}
			g_ready = true;
		}
		return g_list;
	}

	// the scene's moves as OStim's navigation list shows them for a player thread (a watch thread's list is the player UI's)
	json Moves(const std::string& a_sceneId)
	{
		json out = json::array();
		if (!g_ready.load()) return out;
		std::scoped_lock l(g_lock);
		const auto at = g_sceneIndices.find(Lower(a_sceneId));
		if (at == g_sceneIndices.end()) return out;
		for (const auto& nav : g_list[at->second]["navigations"]) {
			if (!nav.is_string()) continue;
			const auto dest = nav.get<std::string>();
			std::string name = dest, final = dest;
			bool transition = false;
			if (const auto d = g_sceneIndices.find(Lower(dest)); d != g_sceneIndices.end()) {
				const auto& e = g_list[d->second];
				if (e.contains("name") && e["name"].is_string()) name = e["name"].get<std::string>();
				if (e.contains("destination") && e["destination"].is_string()) {
					final = e["destination"].get<std::string>();
					transition = true;
				}
			}
			out.push_back({ { "sceneId", dest }, { "dest", final }, { "label", name }, { "transition", transition } });
		}
		return out;
	}

	bool IsTransition(const std::string& a_sceneId)
	{
		if (!g_ready.load()) return false;
		std::scoped_lock l(g_lock);
		const auto at = g_sceneIndices.find(Lower(a_sceneId));
		return at != g_sceneIndices.end() && g_list[at->second]["destination"].is_string();
	}

	std::optional<std::vector<std::string>> SlotTypes(const std::string& a_sceneId)
	{
		if (!g_ready.load()) return std::nullopt;
		std::scoped_lock l(g_lock);
		const auto it = g_slotTypes.find(Lower(a_sceneId));
		if (it == g_slotTypes.end()) return std::nullopt;
		return it->second;
	}

	std::optional<std::vector<char>> SlotSexes(const std::string& a_sceneId)
	{
		if (!g_ready.load()) return std::nullopt;
		std::scoped_lock l(g_lock);
		const auto it = g_sceneSlots.find(Lower(a_sceneId));
		if (it == g_sceneSlots.end()) return std::nullopt;
		std::vector<char> out;
		for (const auto& slot : it->second) out.push_back(slot.sex);
		return out;
	}

	std::optional<std::vector<SlotNeeds>> SlotNeedsOf(const std::string& a_sceneId)
	{
		if (!g_ready.load()) return std::nullopt;
		std::scoped_lock l(g_lock);
		const auto it = g_sceneSlots.find(Lower(a_sceneId));
		const auto types = g_slotTypes.find(Lower(a_sceneId));
		if (it == g_sceneSlots.end() || types == g_slotTypes.end() || types->second.size() != it->second.size()) return std::nullopt;
		std::vector<SlotNeeds> out;
		for (std::size_t i = 0; i < it->second.size(); ++i)
			out.push_back({ types->second[i], it->second[i].sex, { it->second[i].requirements.begin(), it->second[i].requirements.end() } });
		return out;
	}

	PoseClass::Pose PoseOf(const std::string& a_sceneId)
	{
		if (!g_ready.load()) return PoseClass::Pose::Unknown;
		std::scoped_lock l(g_lock);
		const auto it = g_pose.find(Lower(a_sceneId));
		return it == g_pose.end() ? PoseClass::Pose::Unknown : it->second;
	}

	std::optional<std::string> FurnitureOf(const std::string& a_sceneId)
	{
		if (!g_ready.load()) return std::nullopt;
		std::scoped_lock l(g_lock);
		const auto it = g_furniture.find(Lower(a_sceneId));
		if (it == g_furniture.end()) return std::nullopt;
		return it->second;
	}

	bool FurnitureChildOf(std::string a_type, const std::string& a_of)
	{
		const auto want = a_of.empty() ? std::string("none") : Lower(a_of);
		if (a_type.empty()) a_type = "none";
		a_type = Lower(a_type);
		std::scoped_lock l(g_lock);
		for (int i = 0; i < 32; ++i) {   // OStim's isChildOf: itself or any supertype
			if (a_type == want) return true;
			const auto it = g_superType.find(a_type);
			if (it == g_superType.end()) return false;
			a_type = it->second;
		}
		return false;
	}

	namespace
	{
		struct TypeEntry
		{
			RE::BGSPerk* perk = nullptr;
			std::int32_t level = 0;
			std::string  type;
		};
		struct RequirementEntry
		{
			RE::BGSPerk* perk;
			bool meets;
		};
		std::unordered_map<std::string, std::vector<RequirementEntry>> g_requirements;
		std::mutex             g_typeLock;
		bool                   g_typesLoaded = false;
		std::vector<TypeEntry> g_types;           // sorted: highest perk level first, file order on ties
		bool                   g_npcEntry = false;   // a file gives the type "npc" (base OStim's OStimNPC.json)
		json                   g_typeList = json::array();

		// OStim's JsonFileLoader::LoadFilesInFolder + ActorPropertyTable::setup (only the `type` part)
		void LoadTypes()
		{
			const auto root = std::filesystem::path(GameRelative("Data/SKSE/Plugins/OStim/actor properties"));
			std::error_code ec;
			std::set<std::string> names{ "npc" };
			std::size_t files = 0, bad = 0;
			if (!std::filesystem::is_directory(root, ec)) {
				logger::warn("actor types: {} not found (is OStim installed?); people count as npc by the ActorTypeNPC keyword", U8(root));
			} else {
				const auto dh = RE::TESDataHandler::GetSingleton();
				std::string text;
				for (const auto& e : std::filesystem::directory_iterator(root, ec)) {
					const auto& p = e.path();
					if (!U8(p).ends_with(".json")) continue;   // OStim: pathStr.ends_with(".json")
					++files;
					if (!ReadFile(p, text)) {
						++bad;
						continue;
					}
					const auto j = json::parse(text, nullptr, false);   // OStim allows no comments here
					if (j.is_discarded() || !j.is_object()) {
						++bad;
						logger::warn("actor types: {} is malformed; skipped", U8(p));
						continue;
					}
					const auto c = j.find("condition");
					const auto t = j.find("type");
					const auto reqs = j.find("requirements");
					const bool typed = t != j.end() && t->is_string();
					const bool hasRequirements = reqs != j.end() && reqs->is_object();
					if (!typed && !hasRequirements) continue;
					if (c == j.end() || !c->is_object() || !c->contains("mod") || !(*c)["mod"].is_string() || !c->contains("formid") || !(*c)["formid"].is_string()) {
						++bad;
						logger::warn("actor types: {}: no usable condition {{mod, formid}}; skipped", U8(p));
						continue;
					}
					RE::BGSPerk* perk = nullptr;
					try {
						const auto id = static_cast<RE::FormID>(std::stoul((*c)["formid"].get<std::string>(), nullptr, 16));
						const auto mod = (*c)["mod"].get<std::string>();
						perk = mod.empty() ? RE::TESForm::LookupByID<RE::BGSPerk>(id) : (dh ? dh->LookupForm<RE::BGSPerk>(id, mod) : nullptr);
					} catch (...) {
					}
					if (!perk) {
						logger::info("actor types: {}: its condition perk is not loaded; skipped", U8(p));
						continue;
					}
					if (typed) {
						const auto type = Lower(t->get<std::string>());
						g_types.push_back({ perk, static_cast<std::int32_t>(perk->data.level), type });
						names.insert(type);
						if (type == "npc") g_npcEntry = true;
					}
					if (hasRequirements)
						for (const auto& [name, value] : reqs->items())
							if (value.is_boolean()) g_requirements[Lower(name)].push_back({ perk, value.get<bool>() });
				}
			}
			std::ranges::stable_sort(g_types, [](const TypeEntry& a, const TypeEntry& b) { return a.level > b.level; });
			for (auto& [name, list] : g_requirements)
				std::ranges::stable_sort(list, [](const auto& a, const auto& b) { return a.perk->data.level > b.perk->data.level; });
			for (const auto& n : names) g_typeList.push_back(n);
			logger::info("actor types: {} typed entries from {} files ({} skipped): {}", g_types.size(), files, bad, g_typeList.dump());
		}

		void EnsureTypes()
		{
			std::scoped_lock l(g_typeLock);
			if (g_typesLoaded) return;
			g_typesLoaded = true;
			try {
				LoadTypes();
			} catch (const std::exception& e) {
				logger::error("actor types: {}", e.what());
			}
		}
	}

	void PreloadActorTypes()
	{
		std::thread([]() { EnsureTypes(); }).detach();
	}

	json ActorTypes()
	{
		EnsureTypes();
		std::scoped_lock l(g_typeLock);
		return g_typeList;
	}

	std::string ActorType(RE::Actor* a_actor)
	{
		if (!a_actor) return "npc";   // OStim: a null actor meets every condition as an npc
		EnsureTypes();
		bool npcEntry = false;
		{
			std::scoped_lock l(g_typeLock);
			for (const auto& e : g_types)
				if (e.perk->perkConditions.IsTrue(a_actor, a_actor)) return e.type;
			npcEntry = g_npcEntry;
		}
		// OStim's fallback is "" (no slot fits). Without base OStim's npc entry (file or perk missing) people still count as npc.
		if (!npcEntry) {
			const auto kw = RE::TESForm::LookupByID<RE::BGSKeyword>(0x00013794);   // Skyrim.esm ActorTypeNPC
			if (kw && a_actor->HasKeyword(kw)) return "npc";
		}
		return {};
	}

	std::optional<bool> ActorMeets(RE::Actor* a_actor, const std::string& a_requirement)
	{
		if (!a_actor) return true;   // OStim: a null actor meets every requirement
		EnsureTypes();
		const auto dh = RE::TESDataHandler::GetSingleton();
		const auto schlonged = dh ? dh->LookupForm<RE::BGSPerk>(0xEDD, "OStim.esp") : nullptr;   // OStimSchlongifiedCondition
		std::scoped_lock l(g_typeLock);
		const auto it = g_requirements.find(Lower(a_requirement));
		if (it == g_requirements.end()) return false;   // no actor property gives it: never in the set
		// OStim's ActorPropertyList::get: the first entry (highest perk level) whose conditions hold, else false
		std::optional<bool> unsure;   // the schlong entry's value, when it read false here but might hold in OStim's check
		for (const auto& e : it->second) {
			if (e.perk->perkConditions.IsTrue(a_actor, a_actor)) {
				if (unsure && *unsure != e.meets) return std::nullopt;
				return e.meets;
			}
			if (e.perk == schlonged && !unsure) unsure = e.meets;
		}
		if (unsure && *unsure) return std::nullopt;
		return false;
	}

	bool FitsSceneActors(const std::string& a_sceneId, const std::vector<RE::Actor*>& a_actors,
		bool a_checkSex, bool a_checkRequirements)
	{
		const auto types = SlotTypes(a_sceneId);
		if (!types || a_actors.size() != types->size()) return false;
		std::vector<SceneSlot> slots;
		{
			std::scoped_lock l(g_lock);
			const auto it = g_sceneSlots.find(Lower(a_sceneId));
			if (it == g_sceneSlots.end()) return false;
			slots = it->second;
		}
		for (std::size_t i = 0; i < a_actors.size(); ++i) {
			const auto actor = a_actors[i];
			if (ActorType(actor) != (*types)[i]) return false;
			const auto sex = a_checkSex ? Scene::SlotSex(actor) : 'B';
			if (sex != 'B' && slots[i].sex != '*' && sex != slots[i].sex) return false;
			if (!a_checkRequirements) continue;
			std::scoped_lock l(g_typeLock);
			for (const auto& name : slots[i].requirements) {
				const auto it = g_requirements.find(name);
				if (it == g_requirements.end()) return false;
				const auto match = std::ranges::find_if(it->second, [actor](const auto& entry) {
					return entry.perk->perkConditions.IsTrue(actor, actor);
				});
				if (match == it->second.end() || !match->meets) return false;
			}
		}
		return true;
	}

}
