// Script packs (docs/schema.md, docs/api.md): Data/OStimVN/scripts/<pack>/pack.json + *.json, each file a map
// { "<script id>": script }. Loaded at kDataLoaded (PackLoad.cpp reads the folder, without the game); a later pack (by
// folder name) wins a duplicate id.
// Once OStim is there: the beats' scenes checked against its scenes (fallbacks), then the stories' openings and
// pairings against the scene files. The rest of OSV::Scripts: Inheritance.cpp (versions), Gates.cpp (`requires`),
// Seating.cpp (cast binding, version choice, actor order, `setup`), CoSave.cpp (flags in the SKSE co-save) and
// ModEvents.cpp (the ModEvents mods listen to).
#include "ScriptsInternal.h"

namespace OSV::Scripts
{
	namespace
	{
		bool                        g_resolved = false;   // fallback scenes applied (ResolveLocked)
		bool                        g_canResolve = false; // a game has loaded: OStim's scenes are all known
		bool                        g_pairWaitLogged = false;

		std::filesystem::path Root() { return GameRelative("Data/OStimVN/scripts"); }
	}

	void Load()
	{
		auto r = LoadPacks(Root(), kApiVersion);
		for (const auto& line : r.log) {
			if (line.level == 'E') logger::error("{}", line.text);
			else if (line.level == 'W') logger::warn("{}", line.text);
			else logger::info("{}", line.text);
		}
		{
			std::scoped_lock l(g_lock);
			g_state = std::move(r.state);
			g_resolved = false;
			g_pairWaitLogged = false;
			std::scoped_lock pl(g_pickLock);
			g_lastPicks.clear();
		}
		Quests::Load();   // after the scripts: a start names a story; the packs left out (newer API) stay out
	}

	namespace
	{
		// a script's beat ids in file order (the ordered parse); the sorted keys for a script without that record
		std::vector<std::string> BeatIds(const Loaded& a_st, const std::string& a_id, const json& a_sc)
		{
			if (const auto it = a_st.beatOrder.find(a_id); it != a_st.beatOrder.end() && !it->second.empty()) return it->second;
			std::vector<std::string> out;
			if (a_sc.is_object() && a_sc.contains("beats") && a_sc["beats"].is_object())
				for (const auto& [b, v] : a_sc["beats"].items()) out.push_back(b);
			return out;
		}
	}

	namespace detail
	{
		// a script's cast roles in file order
		std::vector<std::string> CastIds(const Loaded& a_st, const std::string& a_id, const json& a_sc)
		{
			std::vector<std::string> out;
			const auto it = a_st.castOrder.find(a_id);
			if (a_sc.is_object() && a_sc.contains("cast") && a_sc["cast"].is_object()) {
				if (it != a_st.castOrder.end())
					for (const auto& r : it->second)
						if (a_sc["cast"].contains(r)) out.push_back(r);
				for (const auto& [r, v] : a_sc["cast"].items())
					if (std::ranges::find(out, r) == out.end()) out.push_back(r);
			}
			return out;
		}
	}

	std::vector<std::string> CastOrder(const std::string& a_id)
	{
		const auto st = State();
		const auto id = st->ids.Resolve(a_id);
		const auto sc = st->all.find(id);
		return sc == st->all.end() ? std::vector<std::string>{} : detail::CastIds(*st, id, *sc);
	}

	namespace
	{
		std::string AnimationPack(const std::string& a_scene, const json& a_requirements)
		{
			const auto id = Lower(a_scene);
			std::string name;
			std::size_t longest = 0;
			for (const auto& req : a_requirements) {
				const auto candidate = StrOf(req, "name");
				if (candidate.empty() || !req.contains("detect") || !req["detect"].is_object() || !req["detect"].contains("scene")) continue;
				const auto& prefixes = req["detect"]["scene"];
				const auto match = [&](const json& a_prefix) {
					if (!a_prefix.is_string()) return;
					const auto& p = a_prefix.get_ref<const std::string&>();
					if (p.size() > longest && id.starts_with(Lower(p))) {
						longest = p.size();
						name = candidate;
					}
				};
				if (prefixes.is_array()) for (const auto& prefix : prefixes) match(prefix);
				else match(prefixes);
			}
			if (!name.empty()) return name;
			constexpr std::pair<std::string_view, std::string_view> packs[] = {
				{ "oare_", "Open Animations RE" }, { "mlc", "Lovemaking Compendium" }, { "bdg_", "Bloo's BDG" },
				{ "billyychair", "Billyy Chair and Bench Pack" }, { "billyytable", "Billyy Table Pack" },
				{ "billyywall", "Billyy Wall Pack" }, { "billyy", "Billyy's animations" },
				{ "oa3pp_", "Open Animations 3P Plus" }, { "mnbv", "Night-blooming Violets" },
				{ "ocr_", "OStim Community Resource" }, { "ocr", "OCreatures" }, { "anubs", "Anub's animations" },
				{ "leito", "Leito's animations" }, { "nibbles", "Nibbles' animations" }, { "ostim", "OStim Standalone" }
			};
			for (const auto& [prefix, pack] : packs)
				if (id.starts_with(prefix)) return std::string(pack);
			return "scene " + a_scene;
		}

		// Resolve scene IDs once OStim's registry is ready. A missing beat with no installed fallback behaves
		// like a beat with no scene. For new threads, PairLocked selects an opening from the resolved beats.
		void PairLocked();

		void ResolveLocked()
		{
			if (g_resolved) return PairLocked();
			if (!g_canResolve || !Scene::Available()) return;
			g_resolved = true;
			auto st = std::make_shared<Loaded>(*g_state);
			auto& all = st->all;
			std::size_t swapped = 0, kept = 0, respelled = 0;
			const auto spell = [&](json& a_v) {
				if (!a_v.is_string()) return;
				const auto s = Scene::SceneSpelling(a_v.get<std::string>());
				if (!s.empty() && s != a_v.get<std::string>()) {
					a_v = s;
					++respelled;
				}
			};
			for (auto& [id, sc] : all.items()) {
				if (!sc.is_object() || !sc.contains("beats") || !sc["beats"].is_object()) continue;
				if (st->off.contains(id)) continue;
				const auto pack = StrOf(sc, "pack");
				const auto req = st->animationRequirements.find(pack);
				const json empty;
				const auto& requirements = req == st->animationRequirements.end() ? empty : req->second;
				std::set<std::string> missing;
				sc.erase("missingAnimationPacks");
				for (auto& [b, beat] : sc["beats"].items()) {
					if (!beat.is_object()) continue;
					beat.erase("sceneMissing");
					if (beat.contains("scene")) spell(beat["scene"]);
					if (beat.contains("fallback") && beat["fallback"].is_array())
						for (auto& f : beat["fallback"]) spell(f);
					else if (beat.contains("fallback")) spell(beat["fallback"]);
					const auto scene = StrOf(beat, "scene");
					if (scene.empty() || Scene::SceneExists(scene)) continue;
					const auto source = AnimationPack(scene, requirements);
					missing.insert(source);
					beat["sceneMissing"] = scene;
					std::vector<std::string> alts;
					if (beat.contains("fallback") && beat["fallback"].is_string()) alts.push_back(beat["fallback"].get<std::string>());
					else if (beat.contains("fallback") && beat["fallback"].is_array())
						for (const auto& f : beat["fallback"]) if (f.is_string()) alts.push_back(f.get<std::string>());
					const auto it = std::find_if(alts.begin(), alts.end(), [](const std::string& s) { return Scene::SceneExists(s); });
					if (it != alts.end()) {
						logger::warn("script {} (pack {}): beat {}: scene {} ({}) is unavailable, using fallback {}", id, pack, b, scene, source, *it);
						beat["scene"] = *it;
						++swapped;
					} else {
						logger::warn("script {} (pack {}): beat {}: scene {} ({}) is unavailable, keeping the current scene", id, pack, b, scene, source);
						beat.erase("scene");
						++kept;
					}
				}
				if (!missing.empty()) sc["missingAnimationPacks"] = missing;
			}
			for (auto& [id, sc] : all.items()) {
				const auto solo = st->ids.Resolve(StrOf(sc, "soloFallback"));
				const auto p = PairingOf(sc);
				const auto v = st->versionOf.find(solo);
				const auto main = st->versionOf.find(id);
				if (solo.empty() || v == st->versionOf.end() || v->second != (main == st->versionOf.end() ? id : main->second) ||
					p.size() != 2 || std::ranges::count_if(p, [](const Slot& x) { return x.type == "npc"; }) != 1 ||
					!sc.contains("missingAnimationPacks") || st->off.contains(id) || st->off.contains(solo)) continue;
				const auto target = PairingOf(all[solo]);
				if (target.size() != 1 || target.front().type != "npc" ||
					std::ranges::any_of(sc["beats"], [](const json& b) {
						return !StrOf(b, "scene").empty() || !StrOf(b, "sequence").empty();
					})) continue;
				st->soloFallbacks[id] = solo;
				auto names = all[solo].value("missingAnimationPacks", std::set<std::string>{});
				for (const auto& name : sc["missingAnimationPacks"]) names.insert(name.get<std::string>());
				all[solo]["missingAnimationPacks"] = names;
			}
			if (swapped || kept) logger::warn("scripts: {} beats use a fallback scene, {} keep the current scene", swapped, kept);
			if (respelled) logger::warn("scripts: {} scene ids were written in another letter case than OStim's: now OStim's", respelled);
			g_state = std::move(st);
			PairLocked();
		}

		// A role's actual actor is bound only at start. Beyond a positions beat the loader can check
		// the cast in any order. Studio checks the specific order along each path.
		std::set<std::string> ReorderedBeats(const json& script)
		{
			const auto& beats = script.at("beats");
			std::set<std::string> result;
			std::vector<std::string> todo;
			for (const auto& [id, beat] : beats.items())
				if (beat.contains("positions")) todo.push_back(id);
			const auto jumps = [&](const json& source) {
				if (source.contains("onClimax"))
					for (const auto& target : source["onClimax"])
						if (target.is_string()) todo.push_back(target.get<std::string>());
			};
			if (!todo.empty()) jumps(script);
			while (!todo.empty()) {
				const auto id = todo.back();
				todo.pop_back();
				if (!beats.contains(id) || !result.insert(id).second) continue;
				const auto& beat = beats[id];
				jumps(beat);
				if (beat.contains("choices"))
					for (const auto& choice : beat["choices"]) todo.push_back(StrOf(choice, "next"));
				if (beat.contains("next")) {
					const auto& next = beat["next"];
					if (next.is_string()) todo.push_back(next.get<std::string>());
					else for (const auto& step : next) todo.push_back(StrOf(step, "beat"));
				}
			}
			return result;
		}

		// Once OStim's scene files are read (Scenes::Preload, a background thread; never on the game thread): every story's
		// opening scene (its resolved start beat's scene, else a stable scene in file order) and its
		// slots and dominant slots (the actor order at a start uses them), and the versions with a `pairing`: seated in
		// that scene's slot order (Seat), then every beat's scene and fallback must have that many actors and take that
		// sex in each slot (the scene files' intendedSex, read the way OStim reads it: "male" / "female", any case,
		// anything else takes any sex). A version that doesn't is off ("scenes"). Until the files are read, versions with
		// a pairing are "pending"; CheckPairings runs this when they are in.
		void PairLocked()
		{
			if (!g_resolved || g_state->pairsChecked) return;
			if (!Scenes::Ready()) {
				if (!g_pairWaitLogged) logger::info("scripts: the scene check waits for OStim's scene files (being read); versions with a pairing are 'pending' until then");
				g_pairWaitLogged = true;
				return;
			}
			auto st = std::make_shared<Loaded>(*g_state);
			auto& all = st->all;
			st->pairsChecked = true;
			std::map<std::string, Slots> slots;   // lower-case scene id -> its slots: type, sex M, F or * (any)
			std::map<std::string, const json*> openings;
			const auto scenes = Scenes::All();
			for (const auto& s : scenes) {
				Slots list;
				bool  tagged = false;
				for (const auto& a : s.value("actors", json::array()))
					tagged = tagged || (a.is_object() && a.value("dominant", false));
				for (const auto& a : s.value("actors", json::array())) {
					const auto sex = Lower(StrOf(a, "intendedSex"));
					const auto type = a.is_object() && a.contains("type") && a["type"].is_string() ? a["type"].get<std::string>() : std::string("npc");
					const bool dom = tagged ? (a.is_object() && a.value("dominant", false)) : list.empty();
					list.push_back({ type, sex == "male" ? 'M' : sex == "female" ? 'F' : '*', dom ? "dom" : "" });
				}
				const auto key = Lower(StrOf(s, "id"));
				slots[key] = std::move(list);
				if (s["destination"].is_null()) openings.emplace(key, &s);
			}
			const auto slotsOf = [&](const std::string& a_scene) -> const Slots* { const auto it = slots.find(Lower(a_scene)); return it == slots.end() ? nullptr : &it->second; };
			// a type no actor-properties file gives: no actor can ever fit it (a typo, or the creature pack is missing)
			std::set<std::string> known;
			for (const auto& t : Scenes::ActorTypes())
				if (t.is_string()) known.insert(t.get<std::string>());
			std::size_t pairOff = 0, seated = 0;
			// A beat's effective scene and installed fallback candidates, with the original slot checks.
			const auto beatScenes = [](const json& beat) {
				std::vector<std::string> list;
				if (!beat.is_object()) return list;
				if (beat.contains("scene") && beat["scene"].is_string()) list.push_back(beat["scene"].get<std::string>());
				if (beat.contains("fallback") && beat["fallback"].is_string()) list.push_back(beat["fallback"].get<std::string>());
				else if (beat.contains("fallback") && beat["fallback"].is_array())
					for (const auto& f : beat["fallback"]) if (f.is_string()) list.push_back(f.get<std::string>());
				return list;
			};
			for (auto& [id, sc] : all.items()) {
				if (!sc.is_object() || !sc.contains("beats") || !sc["beats"].is_object()) continue;
				if (const auto o = st->off.find(id); o != st->off.end() && o->second == "invalid") continue;
				const auto ids = BeatIds(*st, id, sc);
				auto p = PairingOf(sc);
				const auto startBeat = StrOf(sc, "start");
				const auto opening = sc["beats"].find(startBeat);
				const bool missingOpening = opening != sc["beats"].end() && opening->contains("sceneMissing");
				std::size_t castSize = 1;
				if (missingOpening && p.empty() && sc.contains("cast") && sc["cast"].is_object())
					for (const auto& [role, actor] : sc["cast"].items())
						if (role != "player" && StrOf(actor, "id") != "player" && (!actor.is_object() || !actor.contains("optional") || actor["optional"] != true))
							++castSize;
				const auto setup = sc.value("setup", json::object());
				const auto furniture = setup.is_object() ? setup.value("furniture", json()) : json();
				const auto type = furniture.is_string() ? furniture.get<std::string>() : StrOf(furniture, "type");
				const Slots* first = nullptr;
				{
					const auto look = [&](const std::string& b) {
						if (first || !sc["beats"].contains(b)) return;
						const auto scene = StrOf(sc["beats"][b], "scene");
						const auto candidate = openings.find(Lower(scene));
						if (candidate == openings.end() || !Scene::SceneExists(scene)) return;
						const auto& data = *candidate->second;
						const auto& tags = data["tags"];
						// A fallback explicitly authored for the opening beat may use any stable scene.
						if (missingOpening && b != startBeat &&
							std::ranges::find(tags, "intro") == tags.end() && std::ranges::find(tags, "idle") == tags.end()) return;
						const auto on = StrOf(data, "furniture");
						if (!Scenes::FurnitureChildOf(type, on) && (type.empty() || !Scenes::FurnitureChildOf(on, type))) return;
						const auto s = slotsOf(scene);
						if (!s || s->size() < castSize || (!p.empty() && Seat(p, *s, {}).empty())) return;
						first = s;
						st->firstScene[id] = scene;
					};
					look(startBeat);
					for (const auto& b : ids) look(b);
				}
				if (first) {
					st->firstSlots[id] = *first;
					auto& dom = st->domSlots[id];
					for (const auto& x : *first) dom.push_back(x.role == "dom");
				}
				if (p.empty() || st->off.contains(id)) continue;
				const auto reordered = ReorderedBeats(sc);
				if (first) {
					std::vector<std::vector<const Slots*>> beats;
					for (const auto& b : ids) {
						if (reordered.contains(b)) continue;
						auto& list = beats.emplace_back();
						for (const auto& scene : beatScenes(sc["beats"][b]))
							if (const auto s = slotsOf(scene); s && !s->empty() && Scene::SceneExists(scene)) list.push_back(s);
					}
					if (auto q = Seat(p, *first, beats); !q.empty() && !SameSlots(q, p)) {
						logger::info("script {}: pairing {} seated as {} (the slot order of scene {})", id, SlotsText(p), SlotsText(q), st->firstScene[id]);
						sc["pairing"] = PairingJson(q);
						p = std::move(q);
						++seated;
					}
				}
				for (const auto& slot : p)
					if (!known.contains(slot.type))
						logger::warn("script {} (pack {}): pairing type '{}' is no installed actor-properties file's type: no actor fits it", id, StrOf(sc, "pack"), slot.type);
				std::string why;
				for (const auto& b : ids) {
					for (const auto& scene : beatScenes(sc["beats"][b])) {
						const auto s = slotsOf(scene);
						if (!s || !Scene::SceneExists(scene)) continue;
						if (SlotsFit(p, *s) || (reordered.contains(b) && !Seat(p, *s, {}).empty())) continue;
						why = "beat " + b + ": scene " + scene + " has " + std::to_string(s->size()) + " actors (" + SlotsText(*s) + "), the story's actors sit as " + SlotsText(p) +
						      (!Seat(p, *s, {}).empty() ? " (the same actors in other slots: set positions on the beat)" : "");
						break;
					}
					if (!why.empty()) break;
				}
				if (why.empty()) continue;
				logger::warn("script {} (pack {}): {}: the version is off", id, StrOf(sc, "pack"), why);
				st->off[id] = "scenes";
				++pairOff;
			}
			if (seated) logger::info("scripts: {} pairings seated in their first scene's slot order", seated);
			if (pairOff) logger::warn("scripts: {} versions are off (a beat's scene does not fit their pairing)", pairOff);
			logger::info("scripts: scene check done ({} first scenes, {} versions off)", st->firstSlots.size(), pairOff);
			g_state = std::move(st);
		}
	}

	namespace detail
	{
		std::shared_ptr<const Loaded> State()
		{
			std::scoped_lock l(g_lock);
			ResolveLocked();
			return g_state;
		}

		// Use the exact scene that supplied the slot order. A transition can be a beat, never the thread's opening.
		std::string StartSceneOf(const Loaded& a_st, const std::string& a_id)
		{
			const auto it = a_st.firstScene.find(a_id);
			return it == a_st.firstScene.end() ? std::string() : it->second;
		}
	}

	bool ResolveFallbacks()
	{
		std::scoped_lock l(g_lock);
		const bool was = g_resolved;
		g_canResolve = true;
		ResolveLocked();
		return g_resolved && !was;
	}

	bool CheckPairings()
	{
		std::scoped_lock l(g_lock);
		const bool was = g_state->pairsChecked;
		PairLocked();
		return g_state->pairsChecked && !was;
	}

	bool HasPairings()
	{
		const auto st = State();
		for (auto& [id, sc] : st->all.items())
			if (!PairingOf(sc).empty()) return true;
		return false;
	}

	std::string CanonicalId(const std::string& a_id) { return State()->ids.Resolve(a_id); }

	std::string CanonicalBeat(const std::string& a_script, const std::string& a_beat)
	{
		const auto st = State();
		const auto it = st->beatIds.find(st->ids.Resolve(a_script));
		return it == st->beatIds.end() ? a_beat : it->second.Resolve(a_beat);
	}

	json All() { return State()->all; }
	json PortraitStories() { return State()->portraitStories; }

	std::vector<std::string> NewerApiPacks() { return State()->newerApi; }

	std::string Status(const std::string& a_id)
	{
		const auto st = State();
		const auto id = st->ids.Resolve(a_id);
		const auto sc = st->all.find(id);
		if (sc == st->all.end()) return st->newerApiScripts.contains(FoldId(a_id)) ? "newer-api" : "unknown-script";
		if (const auto off = st->off.find(id); off != st->off.end()) return off->second;
		if (!st->pairsChecked) return "pending";

		std::set<std::string> names;
		if (StartSceneOf(*st, id).empty() || st->soloFallbacks.contains(id)) {
			names = sc->value("missingAnimationPacks", std::set<std::string>{});
			if (names.empty()) return "missing:opening-scene";
		} else {
			// A resolved stand-in still contributes to MissingAnimations, but only a beat with no stand-in fails this check.
			const auto req = st->animationRequirements.find(StrOf(*sc, "pack"));
			const json empty;
			const auto& requirements = req == st->animationRequirements.end() ? empty : req->second;
			for (const auto& beat : (*sc)["beats"]) {
				if (const auto scene = StrOf(beat, "sceneMissing"); !scene.empty() && StrOf(beat, "scene").empty())
					names.insert(AnimationPack(scene, requirements));
			}
			if (names.empty()) return {};
		}

		std::string out = "missing:";
		for (auto it = names.begin(); it != names.end(); ++it) {
			if (it != names.begin()) out += ", ";
			out += *it;
		}
		return out;
	}

	json Get(const std::string& a_id)
	{
		const auto st = State();
		const auto it = st->all.find(st->ids.Resolve(a_id));
		return it == st->all.end() ? json() : *it;
	}

	std::string StartScene(const std::string& a_id)
	{
		try {
			const auto st = State();
			return StartSceneOf(*st, st->ids.Resolve(a_id));
		} catch (const std::exception& e) {
			logger::error("script {}: start scene: {}", a_id, e.what());
			return {};
		}
	}

	std::vector<std::string> Triggers(const json& a_script)
	{
		if (!a_script.is_object() || !a_script.contains("trigger")) return { "manual" };
		if (a_script["trigger"].is_string()) return { a_script["trigger"].get<std::string>() };
		std::vector<std::string> out;
		if (a_script["trigger"].is_array())
			for (const auto& t : a_script["trigger"])
				if (t.is_string()) out.push_back(t.get<std::string>());
		return out;
	}

	bool IsWatch(const std::string& a_id)
	{
		try {
			const auto sc = Get(a_id);
			return sc.is_object() && sc.contains("watch") && sc["watch"].is_boolean() && sc["watch"].get<bool>();
		} catch (...) {
			return false;
		}
	}

	bool TestOnly(const json& a_script)
	{
		const auto t = Triggers(a_script);
		return !t.empty() && std::ranges::all_of(t, [](const std::string& s) { return s == "test"; });
	}
}
