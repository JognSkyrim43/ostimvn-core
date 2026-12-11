// Characters: the game's NPCs for the Characters page, and each character's portraits and settings.
// Game data is read on the game thread (an SKSE task the web server's thread waits for). Files are read and written
// through the MO2 VFS like everything else (new files land in MO2's overwrite folder).
#include "Settings.h"
#include "Scene.h"
#include "Scripts.h"
#include "Characters.h"
#include "Text.h"

#include <future>
#include <unordered_map>

namespace OSV::Characters
{
	namespace
	{
		std::mutex g_settingsLock;

		/** run on the game thread and wait for the result (empty json on timeout) */
		json OnGame(std::function<json()> a_fn)
		{
			auto task = std::make_shared<std::packaged_task<json()>>(std::move(a_fn));
			auto result = task->get_future();
			SKSE::GetTaskInterface()->AddTask([task]() { (*task)(); });
			if (result.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
				logger::warn("characters: the game thread did not answer in 3 s");
				return json();
			}
			return result.get();
		}

		std::string Hex6(RE::FormID a_id) { return fmt::format("{:06X}", a_id); }

		// The runtime FormID encodes the defining file. The form's file array can contain overrides.
		std::pair<const RE::TESFile*, RE::FormID> Origin(RE::FormID a_id)
		{
			const auto index = static_cast<std::uint8_t>(a_id >> 24);
			const auto data = RE::TESDataHandler::GetSingleton();
			if (!data || index == 0xFF) return { nullptr, a_id };
			if (index == 0xFE)
				return { data->LookupLoadedLightModByIndex((a_id >> 12) & 0xFFF), a_id & 0xFFF };
			return { data->LookupLoadedModByIndex(index), a_id & 0xFFFFFF };
		}

		/** the NPC record an actor stands for: leveled and templated actors use their root NPC */
		RE::TESNPC* BaseOf(RE::Actor* a_actor)
		{
			auto npc = a_actor ? a_actor->GetActorBase() : nullptr;
			if (npc && npc->IsDynamicForm()) {
				if (const auto root = npc->GetRootFaceNPC()) npc = root;
			}
			return npc;
		}

		std::string IdOfNPC(RE::TESNPC* a_npc)
		{
			if (!a_npc) return {};
			if (a_npc->GetFormID() == 0x7) return "player";
			const auto [file, local] = Origin(a_npc->GetFormID());
			if (!file) return "dynamic|" + fmt::format("{:08X}", a_npc->GetFormID());
			return std::string(file->GetFilename()) + "|" + Hex6(local);
		}

		/** the one placed reference of each unique NPC that has exactly one (base form id -> reference form id). The
		    Studio's quest editor forces a quest alias to it (the compass marker). Read once from every loaded form, on the
		    game thread; unique NPCs' references are persistent, so they are all loaded. */
		const std::unordered_map<RE::FormID, RE::FormID>& UniqueRefs()
		{
			static std::unordered_map<RE::FormID, RE::FormID> refs;
			static bool                                       built = false;
			if (built) return refs;
			built = true;
			std::unordered_map<RE::FormID, int> count;
			auto [map, lock] = RE::TESForm::GetAllForms();
			if (!map) return refs;
			RE::BSReadLockGuard guard{ lock.get() };
			for (const auto& [id, form] : *map) {
				if (!form || form->GetFormType() != RE::FormType::ActorCharacter || form->IsDynamicForm()) continue;
				const auto ref = static_cast<RE::TESObjectREFR*>(form);
				const auto base = ref->GetBaseObject();
				const auto npc = base ? base->As<RE::TESNPC>() : nullptr;
				if (!npc || !npc->IsUnique()) continue;
				if (++count[npc->GetFormID()] == 1) refs[npc->GetFormID()] = ref->GetFormID();
				else refs.erase(npc->GetFormID());
			}
			logger::info("characters: {} unique NPCs with one placed reference", refs.size());
			return refs;
		}

		json Describe(RE::TESNPC* a_npc)
		{
			const auto race = a_npc->GetRace();
			const auto [file, local] = Origin(a_npc->GetFormID());
			json out = { { "id", IdOfNPC(a_npc) }, { "name", std::string(a_npc->GetName()) },
				{ "plugin", file ? std::string(file->GetFilename()) : std::string() },
				{ "formId", Hex6(local & 0xFFFFFF) }, { "race", race ? std::string(race->GetName()) : std::string() },
				{ "female", a_npc->IsFemale() }, { "unique", a_npc->IsUnique() } };
			// a creature: its race lacks Skyrim.esm's ActorTypeNPC keyword (the Studio's quests then default to a prompt,
			// not dialogue). A person who changes form (a werewolf) is not one here: the author sets that form's type
			const auto npcKw = RE::TESForm::LookupByID<RE::BGSKeyword>(0x00013794);
			if (race && npcKw && !race->HasKeyword(npcKw)) out["creature"] = true;
			if (a_npc->IsUnique()) {
				const auto& refs = UniqueRefs();
				if (const auto it = refs.find(a_npc->GetFormID()); it != refs.end()) {
					const auto [owner, ref] = Origin(it->second);
					if (owner) out["ref"] = std::string(owner->GetFilename()) + "|" + Hex6(ref);
				}
			}
			return out;
		}

		using Text::Lower;

		/** "<plugin>|<hex>" -> "<plugin>/<hex>"; "player" -> "player". Empty when the id is not well formed. */
		std::filesystem::path RelOf(const std::string& a_id)
		{
			if (a_id == "player") return "player";
			const auto bar = a_id.find('|');
			if (bar == std::string::npos || bar == 0) return {};
			const auto plugin = a_id.substr(0, bar), hex = a_id.substr(bar + 1);
			if (plugin.find_first_of("\\/:*?\"<>|") != std::string::npos || plugin.find("..") != std::string::npos) return {};
			if (hex.empty() || hex.size() > 8 || hex.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return {};
			return std::filesystem::path(plugin) / hex;
		}

		bool ValidName(const std::string& a_s, std::size_t a_max)
		{
			return !a_s.empty() && a_s.size() <= a_max && a_s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos;
		}
		bool ValidEmotion(const std::string& a_e) { return ValidName(a_e, 32); }

		json ReadJson(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path);
			if (!in) return json::object();
			try {
				auto j = json::parse(in);
				return j.is_object() ? j : json::object();
			} catch (const std::exception& e) {
				logger::warn("characters: {} is not valid JSON ({})", a_path.string(), e.what());
				return json::object();
			}
		}
		bool WriteJson(const std::filesystem::path& a_path, const json& a_j)
		{
			std::error_code ec;
			std::filesystem::create_directories(a_path.parent_path(), ec);
			std::ofstream o(a_path, std::ios::trunc);
			if (!o) return false;
			o << a_j.dump(2);
			return true;
		}

		std::filesystem::path SettingsPath() { return GameRelative("Data/SKSE/Plugins/OStimVN/portraits.json"); }

		/** { characters: { id: {...} }, packOrder: [...], disabled: [...] } (an older flat file becomes "characters") */
		json ReadSettings()
		{
			auto j = ReadJson(SettingsPath());
			j.erase("playingStory");
			if (!j.contains("characters") && !j.contains("packOrder") && !j.empty()) j = json{ { "characters", j } };
			if (!j.contains("characters") || !j["characters"].is_object()) j["characters"] = json::object();
			if (!j.contains("packOrder") || !j["packOrder"].is_array()) j["packOrder"] = json::array();
			if (!j.contains("disabled") || !j["disabled"].is_array()) j["disabled"] = json::array();
			return j;
		}

		/** a character's folder in a pack: pack.json "characters"[id].folder (a readable name, e.g. "lydia"), else the
		    convention <plugin>/<form id> (or player/). Empty when the folder name is not safe. */
		std::filesystem::path CharacterDir(const std::filesystem::path& a_pack, const json& a_manifest, const std::string& a_id)
		{
			if (a_manifest.contains("characters") && a_manifest["characters"].is_object() && a_manifest["characters"].contains(a_id)) {
				const auto& c = a_manifest["characters"][a_id];
				if (c.is_object() && c.contains("folder") && c["folder"].is_string()) {
					const auto f = c["folder"].get<std::string>();
					if (f.empty() || f.find("..") != std::string::npos || f.find_first_of(":*?\"<>|") != std::string::npos) return {};
					return a_pack / std::filesystem::path(f);
				}
			}
			const auto rel = RelOf(a_id);
			return rel.empty() ? std::filesystem::path() : a_pack / rel;
		}

		bool IsEditable(const json& a_manifest)
		{
			const auto editable = a_manifest.find("editable");
			return editable != a_manifest.end() && editable->is_boolean() && editable->get<bool>();
		}

		/** a pack: a folder under the portrait root with an optional pack.json */
		json PackInfo(const std::string& a_id, const json& m, const json& a_stories)
		{
			json p = { { "id", a_id }, { "name", m.value("name", a_id) }, { "author", m.value("author", std::string()) },
				{ "version", m.value("version", std::string()) }, { "description", m.value("description", std::string()) },
				{ "facing", m.value("facing", std::string("left")) == "right" ? "right" : "left" }, { "scale", m.value("scale", 1.0) },
				{ "editable", IsEditable(m) } };
			const auto priority = m.find("priority");
			p["priority"] = priority != m.end() && priority->is_number() ? std::clamp(priority->get<double>(), -1000.0, 1000.0) : 0.0;
			if (const auto role = m.find("role"); role != m.end() && *role == "fallback") p["role"] = *role;
			if (const auto story = a_stories.find(a_id); story != a_stories.end()) p["story"] = *story;
			if (m.contains("characters") && m["characters"].is_object()) p["characters"] = m["characters"];
			return p;
		}
	}

	std::filesystem::path PortraitRoot() { return GameRelative("Data/OStimVN/portraits"); }

	std::string IdOf(RE::Actor* a_actor)
	{
		if (!a_actor) return {};
		if (a_actor->IsPlayerRef()) return "player";
		return IdOfNPC(BaseOf(a_actor));
	}

	json Search(const std::string& a_query, std::size_t a_limit)
	{
		const auto q = Lower(a_query);
		return OnGame([q, a_limit]() {
			json out = json::array();
			const auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh) return out;
			std::vector<RE::TESNPC*> hits;
			for (const auto npc : dh->GetFormArray<RE::TESNPC>()) {
				if (!npc || npc->GetFormID() == 0x7) continue;
				const std::string name = npc->GetName();
				if (name.empty()) continue;
				if (q.empty() ? !npc->IsUnique() : Lower(name).find(q) == std::string::npos) continue;   // no query: named, unique NPCs
				hits.push_back(npc);
			}
			std::sort(hits.begin(), hits.end(), [](auto a, auto b) {
				if (a->IsUnique() != b->IsUnique()) return a->IsUnique();
				return std::string_view(a->GetName()) < std::string_view(b->GetName());
			});
			for (const auto npc : hits) {
				if (out.size() >= a_limit) break;
				out.push_back(Describe(npc));
			}
			return out;
		});
	}

	json Nearby(float a_radius)
	{
		return OnGame([a_radius]() {
			json out = json::array();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto pl = RE::ProcessLists::GetSingleton();
			if (!pc || !pl) return out;
			if (const auto base = pc->GetActorBase()) {
				auto me = Describe(base);
				me["id"] = "player";
				me["name"] = std::string(pc->GetDisplayFullName());
				out.push_back(me);
			}
			for (const auto& h : pl->highActorHandles) {
				const auto a = h.get();
				if (!a || a->IsDead() || a->GetPosition().GetDistance(pc->GetPosition()) > a_radius) continue;
				const auto npc = BaseOf(a.get());
				if (!npc || std::string_view(npc->GetName()).empty()) continue;
				auto d = Describe(npc);
				d["name"] = std::string(a->GetDisplayFullName());
				d["distance"] = static_cast<int>(a->GetPosition().GetDistance(pc->GetPosition()));
				out.push_back(d);
			}
			return out;
		});
	}

	json Packs()
	{
		json out = json::array();
		std::error_code ec;
		if (!std::filesystem::is_directory(PortraitRoot(), ec)) return out;
		const auto stories = Scripts::PortraitStories();
		for (const auto& d : std::filesystem::directory_iterator(PortraitRoot(), ec)) {
			if (!d.is_directory(ec)) continue;
			auto p = PackInfo(d.path().filename().string(), ReadJson(d.path() / "pack.json"), stories);
			// the characters: those pack.json lists, plus convention folders (player/, <plugin>.es?/<form id>/)
			json ids = json::array();
			if (p.contains("characters") && p["characters"].is_object())
				for (const auto& [id, _] : p["characters"].items()) ids.push_back(id);
			for (const auto& a : std::filesystem::directory_iterator(d.path(), ec)) {
				if (!a.is_directory(ec)) continue;
				const auto name = a.path().filename().string();
				if (name == "player") { ids.push_back("player"); continue; }
				const auto ext = Lower(a.path().extension().string());
				if (ext != ".esm" && ext != ".esp" && ext != ".esl") continue;
				for (const auto& b : std::filesystem::directory_iterator(a.path(), ec))
					if (b.is_directory(ec)) ids.push_back(name + "|" + b.path().filename().string());
			}
			std::sort(ids.begin(), ids.end());
			ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
			p["characters"] = ids;
			out.push_back(p);
		}
		return out;
	}

	json Portraits(const std::string& a_id)
	{
		json       out = json::array();
		const auto rel = RelOf(a_id);
		std::error_code ec;
		if (rel.empty() || !std::filesystem::is_directory(PortraitRoot(), ec)) return out;
		const auto stories = Scripts::PortraitStories();
		for (const auto& d : std::filesystem::directory_iterator(PortraitRoot(), ec)) {
			if (!d.is_directory(ec)) continue;
			const auto manifest = ReadJson(d.path() / "pack.json");
			const auto dir = CharacterDir(d.path(), manifest, a_id);
			if (dir.empty() || !std::filesystem::is_directory(dir, ec)) continue;
			const auto info = PackInfo(d.path().filename().string(), manifest, stories);
			json images = json::object();
			for (const auto& f : std::filesystem::directory_iterator(dir, ec)) {
				const auto ext = Lower(f.path().extension().string());
				if (ext != ".png" && ext != ".webp") continue;
				// lexically: under MO2's VFS, relative() resolves to the real mod folder and the URL would climb out
				images[Lower(f.path().stem().string())] = "/portraits/" + f.path().lexically_relative(PortraitRoot()).generic_string();
			}
			if (images.empty()) continue;
			json portrait = { { "pack", info["id"] }, { "name", info["name"] }, { "editable", info["editable"] },
				{ "facing", info["facing"] }, { "scale", info["scale"] }, { "priority", info["priority"] }, { "images", std::move(images) } };
			if (info.contains("role")) portrait["role"] = info["role"];
			if (info.contains("story")) portrait["story"] = info["story"];
			if (info.contains("characters") && info["characters"].contains(a_id)) {
				const auto& c = info["characters"][a_id];
				if (c.contains("facing")) portrait["facing"] = c["facing"];
				if (c.contains("scale")) portrait["scale"] = c["scale"];
				if (const auto sex = c.find("sex"); sex != c.end() && (*sex == "F" || *sex == "M")) portrait["sex"] = *sex;
			}
			out.push_back(std::move(portrait));
		}
		return out;
	}

	json PortraitSettings(bool a_includeStory)
	{
		json settings;
		{
			std::scoped_lock l(g_settingsLock);
			settings = ReadSettings();
		}
		if (a_includeStory) {
			settings["playingStory"] = OnGame([]() -> json {
				const auto id = Scene::PlayingScript();
				if (id.empty()) return nullptr;
				const auto story = Scripts::Get(id);
				if (!story.is_object()) return { { "portraitStory", id }, { "portraitPacks", json::array() } };
				return { { "portraitStory", story["portraitStory"] }, { "portraitPacks", story["portraitPacks"] } };
			});
		}
		return settings;
	}

	bool SetPortraitSettings(const std::string& a_id, const json& a_settings, std::string& a_err)
	{
		if (RelOf(a_id).empty()) { a_err = "bad character id"; return false; }
		std::scoped_lock l(g_settingsLock);
		auto all = ReadSettings();
		json clean = json::object();
		if (a_settings.value("hidden", false)) clean["hidden"] = true;
		if (a_settings.contains("facing")) clean["facing"] = a_settings.value("facing", std::string("left")) == "right" ? "right" : "left";
		if (a_settings.contains("scale")) clean["scale"] = std::clamp(a_settings.value("scale", 1.0), 0.3, 2.0);
		if (a_settings.contains("pack") && ValidName(a_settings.value("pack", std::string()), 64)) clean["pack"] = a_settings["pack"];
		if (clean.empty()) all["characters"].erase(a_id); else all["characters"][a_id] = clean;
		if (!WriteJson(SettingsPath(), all)) { a_err = "cannot write portraits.json"; return false; }
		return true;
	}

	bool SetPackSettings(const json& a_settings, std::string& a_err)
	{
		std::scoped_lock l(g_settingsLock);
		auto all = ReadSettings();
		const auto names = [](const json& a) {
			json out = json::array();
			if (a.is_array()) for (const auto& v : a) if (v.is_string() && ValidName(v.get<std::string>(), 64)) out.push_back(v);
			return out;
		};
		if (a_settings.contains("packOrder")) all["packOrder"] = names(a_settings["packOrder"]);
		if (a_settings.contains("disabled")) all["disabled"] = names(a_settings["disabled"]);
		if (!WriteJson(SettingsPath(), all)) { a_err = "cannot write portraits.json"; return false; }
		return true;
	}

	std::string CreatePack(const std::string& a_name, std::string& a_err)
	{
		std::string id;
		for (const char c : Lower(a_name)) {
			if (std::isalnum(static_cast<unsigned char>(c))) id += c;
			else if (!id.empty() && id.back() != '-') id += '-';
		}
		while (!id.empty() && id.back() == '-') id.pop_back();
		if (id.empty()) id = "my-portraits";
		id = id.substr(0, 48);
		std::error_code ec;
		auto unique = id;
		for (int i = 2; std::filesystem::exists(PortraitRoot() / unique, ec); ++i) unique = id + "-" + std::to_string(i);
		if (!WriteJson(PortraitRoot() / unique / "pack.json", { { "name", a_name.empty() ? "My portraits" : a_name }, { "editable", true }, { "facing", "left" } })) {
			a_err = "cannot create the pack";
			return {};
		}
		logger::info("portrait pack created: {}", unique);
		return unique;
	}

	namespace
	{
		/** the folder to write a character's images in: an editable pack ("user" is created on first use) */
		std::filesystem::path WritableFolder(const std::string& a_pack, const std::string& a_id, std::string& a_err)
		{
			const auto rel = RelOf(a_id);
			if (rel.empty()) { a_err = "bad character id"; return {}; }
			const auto pack = a_pack.empty() ? std::string("user") : a_pack;
			if (!ValidName(pack, 64)) { a_err = "bad pack name"; return {}; }
			const auto dir = PortraitRoot() / pack;
			std::error_code ec;
			if (!std::filesystem::exists(dir / "pack.json", ec)) {
				if (pack != "user") { a_err = "no such pack"; return {}; }
				WriteJson(dir / "pack.json", { { "name", "My portraits" }, { "editable", true }, { "facing", "left" } });
			}
			if (!IsEditable(ReadJson(dir / "pack.json"))) { a_err = "this pack comes from a mod and is read-only"; return {}; }
			return dir / rel;
		}
	}

	bool SavePortrait(const std::string& a_pack, const std::string& a_id, const std::string& a_emotion, const std::string& a_png, std::string& a_err)
	{
		if (!ValidEmotion(a_emotion)) { a_err = "an emotion is a-z, 0-9, _ and -"; return false; }
		const bool png = a_png.size() > 8 && a_png.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0;
		const bool webp = a_png.size() > 12 && a_png.compare(0, 4, "RIFF") == 0 && a_png.compare(8, 4, "WEBP") == 0;
		if (!png && !webp) { a_err = "the image must be a PNG or WebP"; return false; }
		const auto dir = WritableFolder(a_pack, a_id, a_err);
		if (dir.empty()) return false;
		std::error_code ec;
		std::filesystem::create_directories(dir, ec);
		for (const auto* ext : { ".png", ".webp" }) std::filesystem::remove(dir / (a_emotion + ext), ec);
		std::ofstream o(dir / (a_emotion + (png ? ".png" : ".webp")), std::ios::binary | std::ios::trunc);
		if (!o) { a_err = "cannot write the image"; return false; }
		o.write(a_png.data(), static_cast<std::streamsize>(a_png.size()));
		logger::info("portrait saved: {} {} {} ({} bytes)", a_pack, a_id, a_emotion, a_png.size());
		return true;
	}

	bool DeletePortrait(const std::string& a_pack, const std::string& a_id, const std::string& a_emotion, std::string& a_err)
	{
		if (!ValidEmotion(a_emotion)) { a_err = "bad emotion"; return false; }
		const auto dir = WritableFolder(a_pack, a_id, a_err);
		if (dir.empty()) return false;
		std::error_code ec;
		bool any = false;
		for (const auto* ext : { ".png", ".webp" }) any |= std::filesystem::remove(dir / (a_emotion + ext), ec);
		if (!any) { a_err = "no such image"; return false; }
		logger::info("portrait removed: {} {} {}", a_pack, a_id, a_emotion);
		return true;
	}
}
