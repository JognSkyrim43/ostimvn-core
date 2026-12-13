// Loading script packs from a folder (PackLoad.h): no game calls, so the offline harness runs the same code as the DLL.
// Script packs (docs/schema.md, docs/api.md): <root>/<pack>/pack.json + *.json, each file a map { "<script id>": script };
// a later pack (by folder name) wins a duplicate id.
#include "PackLoad.h"
#include "Text.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <numeric>

namespace OSV::Scripts::detail
{
	using Text::Lower;

	namespace
	{
		// the log lines of one load, in order (PackLoader.cpp writes them to OStimVN.log)
		struct Log
		{
			std::vector<LogLine> lines;
			template <class... A>
			void info(std::format_string<A...> a_fmt, A&&... a_args) { lines.push_back({ 'I', std::format(a_fmt, std::forward<A>(a_args)...) }); }
			template <class... A>
			void warn(std::format_string<A...> a_fmt, A&&... a_args) { lines.push_back({ 'W', std::format(a_fmt, std::forward<A>(a_args)...) }); }
			template <class... A>
			void error(std::format_string<A...> a_fmt, A&&... a_args) { lines.push_back({ 'E', std::format(a_fmt, std::forward<A>(a_args)...) }); }
		};

		constexpr const char* kInherited[] = { "title", "trigger", "priority", "cast", "requires", "setup", "sets", "public", "watch", "memory", "memoryInterrupted" };
	}

	const std::vector<std::string>& InheritedFields()
	{
		static const std::vector<std::string> fields(std::begin(kInherited), std::end(kInherited));
		return fields;
	}

	// a string field, "" when missing or not a string
	std::string StrOf(const json& a_j, const char* a_key)
	{
		if (!a_j.is_object()) return {};
		const auto it = a_j.find(a_key);
		return it != a_j.end() && it->is_string() ? it->get<std::string>() : std::string();
	}
	double NumOf(const json& a_j, const char* a_key, double a_default)
	{
		if (!a_j.is_object()) return a_default;
		const auto it = a_j.find(a_key);
		return it != a_j.end() && it->is_number() ? it->get<double>() : a_default;
	}

	std::string StoryOf(const Loaded& a_st, const std::string& a_id)
	{
		const auto id = a_st.ids.Resolve(a_id);
		const auto it = a_st.versionOf.find(id);
		return it == a_st.versionOf.end() ? id : it->second;
	}

	// `pairing`: a string of M / F / * letters (npc slots), or a list of { type, sex }: type defaults to "npc"; sex
	// defaults to "*" for creature slots and is required for npc slots. 1 to 8 slots. "" or the error
	std::string ParsePairing(const json& a_p, Slots& a_out)
	{
		a_out.clear();
		if (a_p.is_string()) {
			const auto s = a_p.get<std::string>();
			if (s.empty() || s.size() > 8 || !std::ranges::all_of(s, [](char c) { return c == 'M' || c == 'F' || c == '*'; }))
				return "is not 1 to 8 M, F and * letters (\"MF\", \"FF\", \"F*\")";
			for (const char c : s) a_out.push_back({ "npc", c });
			return {};
		}
		if (!a_p.is_array()) return "is neither letters (\"MF\") nor a list of slots ([{\"sex\":\"F\"},{\"type\":\"troll\"}])";
		if (a_p.empty() || a_p.size() > 8) return "needs 1 to 8 slots";
		for (std::size_t i = 0; i < a_p.size(); ++i) {
			const auto& e = a_p[i];
			const auto  at = "slot " + std::to_string(i + 1) + " ";
			if (!e.is_object()) return at + "is not an object";
			Slot slot;
			if (e.contains("type")) {
				if (!e["type"].is_string() || e["type"].get<std::string>().empty()) return at + "type is not a non-empty string";
				slot.type = Lower(e["type"].get<std::string>());
			}
			if (e.contains("sex")) {
				const auto sex = e["sex"].is_string() ? e["sex"].get<std::string>() : std::string();
				if (sex != "M" && sex != "F" && sex != "*") return at + "sex is not \"M\", \"F\" or \"*\"";
				slot.sex = sex[0];
			} else if (slot.type == "npc") {
				return at + "is a person (npc) slot without a sex (\"M\", \"F\" or \"*\")";
			}
			a_out.push_back(std::move(slot));
		}
		return {};
	}

	// the script's pairing slots; empty when it has none (or an invalid one: that script is off anyway)
	Slots PairingOf(const json& a_sc)
	{
		Slots out;
		if (!a_sc.is_object() || !a_sc.contains("pairing") || !ParsePairing(a_sc["pairing"], out).empty()) out.clear();
		return out;
	}

	// for logs and the duplicate check: "MF" when every slot is npc, else "F, troll" (a creature slot's sex only when set)
	std::string SlotsText(const Slots& a_slots)
	{
		const bool people = std::ranges::all_of(a_slots, [](const Slot& s) { return s.type == "npc"; });
		std::string out;
		for (const auto& s : a_slots) {
			if (people) {
				out += s.sex;
				continue;
			}
			if (!out.empty()) out += ", ";
			out += s.type == "npc" ? std::string(1, s.sex) : (s.sex == '*' ? s.type : s.type + " " + s.sex);
		}
		return out;
	}

	// a pairing whatever its order (who is in it): the duplicate-pairing check ("MF" and "FM" are the same people)
	std::string WhoText(Slots a_slots)
	{
		std::ranges::sort(a_slots, [](const Slot& a, const Slot& b) { return a.type != b.type ? a.type < b.type : a.sex < b.sex; });
		return SlotsText(a_slots);
	}

	namespace
	{
		// The types the DLL reads, checked once at load: a wrong type would throw (nlohmann) where the script is read. ""
		// or what is wrong.
		// a seat scene: an id, or { "M": id, "F": id } (one of them at least)
		bool SeatSceneOk(const json& a_v)
		{
			if (a_v.is_string()) return true;
			if (!a_v.is_object() || a_v.empty()) return false;
			for (const auto& [k, v] : a_v.items())
				if ((k != "M" && k != "F") || !v.is_string()) return false;
			return true;
		}

		// setup.seat, a beat's seat or focus, or then.swap (API 5)
		bool UsesSeat(const json& a_sc)
		{
			if (a_sc.contains("setup") && a_sc["setup"].is_object() && a_sc["setup"].contains("seat")) return true;
			if (!a_sc.contains("beats") || !a_sc["beats"].is_object()) return false;
			for (const auto& [b, beat] : a_sc["beats"].items())
				if (beat.is_object() && (beat.contains("seat") || beat.contains("focus"))) return true;
				else if (beat.is_object() && beat.contains("then") && beat["then"].is_object() && beat["then"].contains("swap")) return true;
			return false;
		}

		std::string BadType(const json& a_sc)
		{
			const auto strList = [](const json& j) { return j.is_array() && std::ranges::all_of(j, [](const json& x) { return x.is_string(); }); };
			if (a_sc.contains("start") && !a_sc["start"].is_string()) return "start is not a beat id (a string)";
			if (a_sc.contains("title") && !(a_sc["title"].is_string() || a_sc["title"].is_object())) return "title is not a text";
			if (a_sc.contains("public") && !a_sc["public"].is_boolean()) return "public must be true or false";
			if (!a_sc.contains("beats") || !a_sc["beats"].is_object()) return "beats is not an object { beat id: beat }";
			for (const auto& [b, beat] : a_sc["beats"].items()) {
				const auto at = "beat " + b + ": ";
				if (!beat.is_object()) return at + "is not an object";
				if (beat.contains("scene") && !beat["scene"].is_string()) return at + "scene is not a scene id";
				if (beat.contains("fallback") && !(beat["fallback"].is_string() || strList(beat["fallback"]))) return at + "fallback is not a scene id or a list of them";
				if (beat.contains("next")) {
					const auto& next = beat["next"];
					if (!next.is_string() && !(next.is_array() && !next.empty() && std::ranges::all_of(next, [](const json& n) {
						return n.is_object() && n.contains("beat") && n["beat"].is_string();
					}))) return at + "next is not a beat id or a list of { beat, requires? }";
				}
				if (beat.contains("positions") && !strList(beat["positions"])) return at + "positions is not a list of roles";
				if (beat.contains("speed") && !beat["speed"].is_number()) return at + "speed is not a number";
				if (beat.contains("choices") && !(beat["choices"].is_array() && std::ranges::all_of(beat["choices"], [](const json& c) { return c.is_object() && (!c.contains("next") || c["next"].is_string()); })))
					return at + "choices is not a list of { text, next }";
				if (beat.contains("say") && !beat["say"].is_array()) return at + "say is not a list of lines";
				for (const auto key : { "say", "choices", "next" }) {
					if (!beat.contains(key) || !beat[key].is_array()) continue;
					for (const auto& entry : beat[key]) {
						if (!entry.contains("requires")) continue;
						const auto& rq = entry["requires"];
						if (auto why = BadRequirements(rq); !why.empty()) return at + key + ": " + why;
						if (rq.contains("furniture")) return at + key + ": requires.furniture only applies to story starts";
					}
				}
				if (beat.contains("sets") && !beat["sets"].is_object()) return at + "sets is not an object";
				if (beat.contains("then")) {
					// a story's end that leads on (SceneStart.cpp Chain): { story, furniture?, ref?, radius?, fallback? }
					const auto& t = beat["then"];
					if (!t.is_object() || !t.contains("story") || !t["story"].is_string()) return at + "then is not { story, furniture, ... }";
					for (const char* k : { "furniture", "ref", "fallback" })
						if (t.contains(k) && !t[k].is_string()) return at + "then." + k + " is not a string";
					if (t.contains("radius") && !t["radius"].is_number()) return at + "then.radius is not a number";
					if (t.contains("join") && !t["join"].is_boolean()) return at + "then.join is not true / false";
					// swap places (API 5): the main-scene role who leaves for the seat; the player takes their place
					if (t.contains("swap")) {
						if (!t["swap"].is_string() || t["swap"].get<std::string>().empty()) return at + "then.swap is not a cast role";
						if (t.contains("join") || t.contains("furniture")) return at + "then.swap goes with neither join nor furniture";
					}
				}
				if (beat.contains("leave") && !beat["leave"].is_boolean()) return at + "leave is not true / false";
				// a seated watch (API 5): the player's seat thread and the camera's focus
				if (beat.contains("seat")) {
					const auto& s = beat["seat"];
					if (!s.is_string() && !s.is_object()) return at + "seat is not a scene or { scene, speed, climax, undress, dress }";
					if (s.is_object()) {
						if (s.contains("scene") && !SeatSceneOk(s["scene"])) return at + "seat.scene is not a scene id or { \"M\": id, \"F\": id }";
						if (s.contains("speed") && !s["speed"].is_number_integer()) return at + "seat.speed is not a whole number";
						if (s.contains("climax") && s["climax"] != "now") return at + "seat.climax is not \"now\"";
					}
				}
				if (beat.contains("focus") && beat["focus"] != "main" && beat["focus"] != "seat") return at + "focus is not \"main\" or \"seat\"";
			}
			if (a_sc.contains("priority") && !a_sc["priority"].is_number()) return "priority is not a number";
			if (a_sc.contains("trigger") && !(a_sc["trigger"].is_string() || strList(a_sc["trigger"]))) return "trigger is not a string or a list of strings";
			if (a_sc.contains("sets") && !a_sc["sets"].is_object()) return "sets is not an object";
			if (a_sc.contains("watch") && !a_sc["watch"].is_boolean()) return "watch is not true / false";
			if (a_sc.contains("cast")) {
				if (!a_sc["cast"].is_object()) return "cast is not an object { role: { id, optional, name } }";
				for (const auto& [r, c] : a_sc["cast"].items()) {
					if (!c.is_object()) return "cast." + r + " is not an object";
					if (c.contains("id") && !c["id"].is_string()) return "cast." + r + ".id is not a string";
					if (c.contains("optional") && !c["optional"].is_boolean()) return "cast." + r + ".optional is not true / false";
					// the speaker tab's name (a text like a line's: a string in the pack's language or { language: text })
					if (c.contains("name")) {
						const auto& n = c["name"];
						if (!(n.is_string() || (n.is_object() && !n.empty() && std::ranges::all_of(n, [](const json& t) { return t.is_string(); }))))
							return "cast." + r + ".name is not a text (a string or { \"en\": ..., \"ru\": ... })";
					}
				}
			}
			if (a_sc.contains("requires")) if (auto why = BadRequirements(a_sc["requires"]); !why.empty()) return why;
			if (a_sc.contains("setup")) {
				const auto& su = a_sc["setup"];
				if (!su.is_object()) return "setup is not an object";
				for (const auto k : { "positions", "dominant" })
					if (su.contains(k) && !strList(su[k])) return std::string("setup.") + k + " is not a list of roles";
				for (const auto k : { "undress", "auto", "postDialogue" })
					if (su.contains(k) && !su[k].is_boolean()) return std::string("setup.") + k + " is not true / false";
				if (su.contains("duration") && !su["duration"].is_number()) return "setup.duration is not a number (minutes)";
				if (su.contains("seat")) {
					const auto& s = su["seat"];
					if (!s.is_object()) return "setup.seat is not an object { who, furniture, scene, radius, required, summon, undress }";
					for (const auto k : { "who", "furniture", "ref" })
						if (s.contains(k) && !s[k].is_string()) return std::string("setup.seat.") + k + " is not a string";
					if (s.contains("furniture") && s["furniture"] != "chair" && s["furniture"] != "bench" && s["furniture"] != "none")
						return "setup.seat.furniture is not chair, bench or none";
					if (s.contains("radius") && !s["radius"].is_number()) return "setup.seat.radius is not a number";
					if (s.contains("required") && !s["required"].is_boolean()) return "setup.seat.required is not true / false";
					if (s.contains("summon") && !s["summon"].is_boolean()) return "setup.seat.summon is not true / false";
					if (s.contains("scene") && !SeatSceneOk(s["scene"])) return "setup.seat.scene is not a scene id or { \"M\": id, \"F\": id }";
				}
				if (su.contains("furniture")) {
					const auto& f = su["furniture"];
					if (!(f.is_boolean() || f.is_string() || f.is_null() || f.is_object())) return "setup.furniture is not false or { type, radius, required }";
					if (f.is_object() && ((f.contains("type") && !f["type"].is_string()) || (f.contains("radius") && !f["radius"].is_number()) ||
											 (f.contains("required") && !f["required"].is_boolean())))
						return "setup.furniture: type is a string, radius a number, required true / false";
				}
			}
			return {};
		}

		// pairing versions (docs/versions.md): a version names its story's main script and inherits its fields
		std::vector<std::string> InheritVersions(const std::shared_ptr<Loaded>& st, Log& log)
		{
			auto& all = st->all;
			std::vector<std::string> versions;
			for (auto& [id, sc] : all.items()) {
				Slots tmp;
				if (const auto err = sc.contains("pairing") ? ParsePairing(sc["pairing"], tmp) : std::string(); !err.empty()) {
					log.error("scripts: '{}' (pack {}): pairing {} {}: the script is off", id, StrOf(sc, "pack"), sc["pairing"].dump(), err);
					st->off[id] = "invalid";
				}
				if (!sc.contains("versionOf")) continue;
				const auto ref = StrOf(sc, "versionOf");
				const auto main = st->ids.Resolve(ref);
				std::string bad;
				if (main.empty() || !all.contains(main)) bad = "names no script";
				else if (main == id) bad = "names itself";
				else if (all[main].contains("versionOf")) bad = "names a version, not a main script";
				else if (StrOf(all[main], "pack") != StrOf(sc, "pack")) bad = "names a script of another pack";
				if (!bad.empty()) {
					log.error("scripts: '{}' (pack {}): versionOf '{}' {}: the version is off", id, StrOf(sc, "pack"), ref, bad);
					st->off[id] = "invalid";
					continue;
				}
				if (!sc.contains("cast")) st->castOrder[id] = st->castOrder[main];
				for (const auto k : kInherited)
					if (!sc.contains(k) && all[main].contains(k)) sc[k] = all[main][k];
				sc["versionOf"] = main;
				st->versionOf[id] = main;
				versions.push_back(id);
			}
			return versions;
		}
	}

	LoadResult LoadPacks(const std::filesystem::path& a_root, int a_api)
	{
		Log log;
		auto st = std::make_shared<Loaded>();
		auto& all = st->all;
		std::map<std::string, std::size_t> order;   // file order of every script id (packs by folder name, files by name)
		std::map<std::string, std::int64_t> packApi;   // pack folder -> its pack.json "api" (missing: 1)
		std::size_t n = 0;
		std::error_code ec;
		std::vector<std::filesystem::path> packs;
		if (std::filesystem::is_directory(a_root, ec)) {
			for (const auto& d : std::filesystem::directory_iterator(a_root, ec))
				if (d.is_directory(ec) && std::filesystem::exists(d.path() / "pack.json", ec)) packs.push_back(d.path());
		}
		std::ranges::sort(packs);
		std::size_t files = 0;
		for (const auto& p : packs) {
			const auto pack = p.filename().string();
			// pack.json "language": the main language the pack's texts are written in (a plain string text is in it); the
			// page falls back to it for a language a text has no translation in. Missing: English
			std::string language = "en";
			std::string portraitStory = pack;
			json portraitPacks = json::array();
			bool newerApi = false;
			// pack.json "api": the lowest API version the pack needs (missing = 1). A newer one: the pack is left out
			try {
				std::ifstream in(p / "pack.json", std::ios::binary);
				const auto    meta = json::parse(in);
				if (const auto l = StrOf(meta, "language"); l.size() == 2 && std::ranges::all_of(l, [](char c) { return c >= 'a' && c <= 'z'; }))
					language = l;
				else if (meta.is_object() && meta.contains("language"))
					log.warn("scripts: pack {}: pack.json \"language\" {} is not a two-letter code; English is used", pack, meta["language"].dump());
				if (meta.is_object() && meta.contains("api")) {
					const auto& api = meta["api"];
					if (!api.is_number_integer() || api.get<std::int64_t>() < 1)
						log.warn("scripts: pack {}: pack.json \"api\" {} is not a whole number >= 1; ignored", pack, api.dump());
					else if (packApi[pack] = api.get<std::int64_t>(); api.get<std::int64_t>() > a_api) {
						log.warn("scripts: pack {} needs API {}, this OStim VN has API {}: the pack is left out (update OStim VN)", pack,
							api.get<std::int64_t>(), a_api);
						st->newerApi.push_back(pack);
						newerApi = true;
					}
				}
				if (!newerApi) {
					if (const auto name = StrOf(meta, "name"); !name.empty()) portraitStory = name;
					if (const auto r = meta.find("requires"); r != meta.end() && r->is_array()) st->animationRequirements[pack] = *r;
					if (const auto ids = meta.find("portraits"); ids != meta.end() && ids->is_array()) {
						for (const auto& id : *ids) {
							if (!id.is_string()) continue;
							const auto& name = id.get_ref<const std::string&>();
							if (name.empty() || name.size() > 64 || name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos) continue;
							portraitPacks.push_back(name);
							if (!st->portraitStories.contains(name)) st->portraitStories[name] = portraitStory;
						}
					}
				}
			} catch (const std::exception& e) {
				log.warn("scripts: pack {}: pack.json does not load ({}); the pack loads anyway", pack, e.what());
			}
			std::vector<std::filesystem::path> list;
			for (const auto& f : std::filesystem::directory_iterator(p, ec))
				// quests.json is the pack's quests (QuestLoad.cpp), not scripts
				if (f.is_regular_file(ec) && f.path().extension() == ".json" && f.path().filename() != "pack.json" && f.path().filename() != "quests.json") list.push_back(f.path());
			std::ranges::sort(list);
			for (const auto& f : list) {
				try {
					std::ifstream in(f, std::ios::binary);
					const auto    data = nlohmann::ordered_json::parse(in);   // file order: a story's versions, beats and cast come in it
					for (auto& [id, sc] : data.items()) {
						if (!sc.is_object()) continue;
						if (newerApi) {
							st->newerApiScripts.insert(FoldId(id));
							continue;
						}
						if (all.contains(id)) log.warn("scripts: '{}' in pack {} replaces the one in pack {}", id, pack, all[id].value("pack", "?"));
						if (const auto first = st->ids.Add(id); !first.empty())
							log.warn("scripts: ids '{}' and '{}' differ only by case; non-exact spelling resolves to '{}'", first, id, first);
						auto copy = json::parse(sc.dump());
						copy["pack"] = pack;
						copy["language"] = language;
						copy["portraitPacks"] = portraitPacks;
						copy["portraitStory"] = portraitStory;
						all[id] = std::move(copy);
						order[id] = n++;
						auto& beats = st->beatOrder[id];
						beats.clear();
						auto& beatIds = st->beatIds[id];
						beatIds = {};
						if (sc.contains("beats") && sc["beats"].is_object()) {
							for (auto& [b, v] : sc["beats"].items()) {
								beats.push_back(b);
								if (const auto first = beatIds.Add(b); !first.empty())
									log.warn("script '{}': beat ids '{}' and '{}' differ only by case; non-exact spelling resolves to '{}'", id, first, b, first);
							}
						}
						auto& cast = st->castOrder[id];
						cast.clear();
						if (sc.contains("cast") && sc["cast"].is_object())
							for (auto& [r, v] : sc["cast"].items()) cast.push_back(r);
					}
					if (!newerApi) ++files;
				} catch (const std::exception& e) {
					log.error("scripts: {} does not load: {}", f.string(), e.what());
				}
			}
		}

		std::vector<std::string> versions = InheritVersions(st, log);
		// the types the DLL reads: a wrong one turns the script off here, not into an exception mid-scene
		for (auto& [id, sc] : all.items()) {
			if (st->off.contains(id)) continue;
			if (const auto why = BadType(sc); !why.empty()) {
				log.error("scripts: '{}' (pack {}): {}: the script is off", id, StrOf(sc, "pack"), why);
				st->off[id] = "invalid";
			}
		}
		// the seat and focus fields need API 5: an older pack that uses them would play without them on an older DLL
		for (auto& [id, sc] : all.items()) {
			if (st->off.contains(id) || !UsesSeat(sc)) continue;
			const auto pack = StrOf(sc, "pack");
			const auto api = packApi.contains(pack) ? packApi[pack] : 1;
			if (api < 5) {
				log.error("scripts: '{}' (pack {}): setup.seat, a beat's seat or focus, or then.swap needs \"api\": 5 in pack.json (it says {}): the script is off", id, pack, api);
				st->off[id] = "invalid";
			}
		}
		for (auto& [id, sc] : all.items())
			if (!sc.contains("versionOf")) st->groups[id] = { id };
		std::ranges::sort(versions, [&](const std::string& a, const std::string& b) { return order[a] < order[b]; });
		for (const auto& v : versions) st->groups[st->versionOf[v]].push_back(v);
		for (const auto& [main, list] : st->groups) {
			std::map<std::string, std::string> seen;
			for (const auto& v : list) {
				const auto p = PairingOf(all[v]);
				if (p.empty()) continue;
				const auto key = WhoText(p);   // in any order: "MF" and "FM" are the same people
				if (seen.contains(key)) log.warn("scripts: story '{}': '{}' and '{}' have the same pairing {} (in any order); the first one always wins", main, seen[key], v, SlotsText(p));
				else seen[key] = v;
			}
		}
		log.info("scripts: {} scripts ({} stories, {} versions) from {} files in {} packs (API {}{})", all.size(), st->groups.size(), versions.size(), files,
			packs.size() - st->newerApi.size(), a_api, st->newerApi.empty() ? std::string() : ", " + std::to_string(st->newerApi.size()) + " left out: need a newer API");
		return { std::move(st), std::move(log.lines) };
	}
}
