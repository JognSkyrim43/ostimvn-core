// Binding a script's cast to actors, choosing the version of a story that fits them, and the actor order for
// OStim's slots (the pairing, setup.dominant and setup.positions; tools/test-seating.js mirrors it).
#include "ScriptsInternal.h"
#include "RefusalDetail.h"

namespace OSV::Scripts
{
	namespace
	{
		std::atomic<std::int64_t>     g_testUntil{ 0 };   // steady-clock ms: OSVCall may start `trigger: test` scripts until then
	}

	namespace detail
	{
		json PairingJson(const Slots& a_slots)
		{
			json out = json::array();
			for (const auto& s : a_slots) out.push_back({ { "type", s.type }, { "sex", std::string(1, s.sex) } });
			return out;
		}

		// a pairing slot takes a scene slot when the types are equal and the sexes don't clash
		bool SlotsFit(const Slots& a_pairing, const Slots& a_scene)
		{
			if (a_pairing.size() != a_scene.size()) return false;
			for (std::size_t i = 0; i < a_scene.size(); ++i)
				if (a_scene[i].type != a_pairing[i].type || !(a_pairing[i].sex == '*' || a_scene[i].sex == '*' || a_pairing[i].sex == a_scene[i].sex)) return false;
			return true;
		}

		bool SameSlots(const Slots& a_a, const Slots& a_b)
		{
			return a_a.size() == a_b.size() && std::ranges::equal(a_a, a_b, [](const Slot& x, const Slot& y) { return x.type == y.type && x.sex == y.sex; });
		}

		// A pairing says who is in the story, in any order; OStim fills a scene's slots in order and keeps each actor in its
		// slot. So the pairing is seated in the order of the story's first scene. Of the orders that fit it, the one that
		// fits every beat (a_beats: each beat's scenes' slots; a beat fits when all of them do), else the most beats; a tie
		// keeps the pairing's own order, then the first permutation (CheckCore.seatSlots). Empty when no order fits.
		Slots Seat(const Slots& a_pairing, const Slots& a_scene, const std::vector<std::vector<const Slots*>>& a_beats)
		{
			if (a_pairing.size() != a_scene.size() || a_pairing.empty()) return {};
			std::vector<std::size_t> idx(a_pairing.size());
			std::iota(idx.begin(), idx.end(), std::size_t{ 0 });
			Slots     best;
			long long bestN = -1;
			do {
				Slots q;
				for (const auto i : idx) q.push_back(a_pairing[i]);
				if (!SlotsFit(q, a_scene)) continue;
				const auto n = std::ranges::count_if(a_beats, [&](const std::vector<const Slots*>& b) { return std::ranges::all_of(b, [&](const Slots* s) { return SlotsFit(q, *s); }); });
				if (n > bestN) {
					best = std::move(q);
					bestN = n;
				}
				if (bestN == static_cast<long long>(a_beats.size())) break;
			} while (a_pairing.size() <= 8 && std::next_permutation(idx.begin(), idx.end()));
			return best;
		}
	}

	namespace
	{
		std::int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

		using RoleMap = std::map<std::string, RE::Actor*>;

		// The cast bound to the actors, once, on the order they are given in (so `positions` and `dominant` name actors,
		// whatever slot they end up in; CheckCore.bindCast): "player" (or id "player") is the player; a role with a
		// character id takes the first actor with that id (any letter case); the other roles, in cast (file) order, take
		// the actors left that are not the player, in the given order. False when a role that is not optional finds none.
		bool BindIn(const std::vector<std::string>& a_order, const json& a_sc, const std::vector<RE::Actor*>& a_actors, RoleMap& a_out,
			const RoleMap* a_preferred = nullptr)
		{
			a_out.clear();
			if (!a_sc.is_object() || !a_sc.contains("cast") || !a_sc["cast"].is_object()) return true;
			const auto  pc = RE::PlayerCharacter::GetSingleton();
			const auto& cast = a_sc["cast"];
			std::vector<std::pair<RE::Actor*, std::string>> others;   // with their character ids, once
			for (const auto a : a_actors)
				if (a && a != pc) others.emplace_back(a, Characters::IdOf(a));
			std::set<RE::Actor*> used;
			const auto optional = [](const json& c) { return c.is_object() && c.contains("optional") && c["optional"].is_boolean() && c["optional"].get<bool>(); };
			const auto prefer = [&](const std::string& a_role) -> RE::Actor* {
				if (!a_preferred) return nullptr;
				const auto it = a_preferred->find(a_role);
				return it != a_preferred->end() ? it->second : nullptr;
			};
			for (const auto& role : a_order) {
				const auto& c = cast[role];
				const auto  id = StrOf(c, "id");
				if (role == "player" || id == "player") {
					a_out[role] = pc;
					continue;
				}
				if (id.empty()) continue;
				const auto matches = [&](const auto& o) { return !used.contains(o.first) && SameIdNoCase(o.second, id); };
				auto it = others.end();
				if (const auto actor = prefer(role))
					it = std::ranges::find_if(others, [&](const auto& o) { return o.first == actor && matches(o); });
				if (it == others.end()) it = std::ranges::find_if(others, matches);
				if (it == others.end()) {
					if (optional(c)) continue;
					return false;
				}
				used.insert(it->first);
				a_out[role] = it->first;
			}
			// Retain actors for shared unnamed roles before giving unbound roles the remaining slots.
			if (a_preferred) {
				for (const auto& role : a_order) {
					if (a_out.contains(role) || !StrOf(cast[role], "id").empty()) continue;
					const auto actor = prefer(role);
					if (actor && std::ranges::find(others, actor, [](const auto& a_entry) { return a_entry.first; }) != others.end() && used.insert(actor).second)
						a_out[role] = actor;
				}
			}
			for (const auto& role : a_order) {
				const auto& c = cast[role];
				if (a_out.contains(role) || !StrOf(c, "id").empty()) continue;
				const auto it = std::ranges::find_if(others, [&](const auto& o) { return !used.contains(o.first); });
				if (it == others.end()) {
					if (optional(c)) continue;
					return false;
				}
				used.insert(it->first);
				a_out[role] = it->first;
			}
			return true;
		}
	}

	void AllowTest() { g_testUntil = NowMs() + 10000; }
	bool TestAllowed() { return NowMs() < g_testUntil.load(); }

	bool Bind(const json& a_script, const std::vector<RE::Actor*>& a_actors, std::map<std::string, RE::Actor*>& a_out)
	{
		std::vector<std::string> order;
		if (a_script.is_object() && a_script.contains("cast") && a_script["cast"].is_object())
			for (const auto& [r, v] : a_script["cast"].items()) order.push_back(r);
		return BindIn(order, a_script, a_actors, a_out);
	}

	namespace
	{
		// an actor as OStim matches it to a slot: its type (Scenes::ActorType) and its sex (Scene::SlotSex: M, F or B)
		struct Who
		{
			std::string type;
			char        sex = 'M';
		};
		using WhoMap = std::map<RE::Actor*, Who>;

		WhoMap WhoOf(const std::vector<RE::Actor*>& a_actors)
		{
			WhoMap out;
			for (const auto a : a_actors)
				if (a && !out.contains(a)) out[a] = { Scenes::ActorType(a), Scene::SlotSex(a) };
			return out;
		}

		// Does each actor fit its slot (a pairing's or a scene's)? The type must be equal (OStim: condition.type ==
		// other.type); then the sex, as OStim fills slots: 'B' (a female OStim lets take male slots, "futa uses male
		// role") fits M and F when a_loose, else only F (her game sex), so a version written for the game sexes is preferred.
		bool Fits(const Slots& a_slots, const std::vector<RE::Actor*>& a_actors, const WhoMap& a_who, bool a_loose)
		{
			if (a_slots.size() != a_actors.size()) return false;
			for (std::size_t i = 0; i < a_actors.size(); ++i) {
				const auto it = a_who.find(a_actors[i]);
				if (it == a_who.end() || it->second.type != a_slots[i].type) return false;
				const auto p = a_slots[i].sex;
				if (p == '*') continue;
				const auto s = it->second.sex;
				if (s == 'B' ? !(a_loose || p == 'F') : p != s) return false;
			}
			return true;
		}

		bool TypesFit(const Slots& a_slots, const std::vector<RE::Actor*>& a_actors, const WhoMap& a_who)
		{
			if (a_slots.size() != a_actors.size()) return false;
			for (std::size_t i = 0; i < a_actors.size(); ++i) {
				const auto it = a_who.find(a_actors[i]);
				if (it == a_who.end() || it->second.type != a_slots[i].type) return false;
			}
			return true;
		}

		RE::Actor* RoleActor(const std::string& a_name, const RoleMap& a_roles)
		{
			if (a_name == "player") return RE::PlayerCharacter::GetSingleton();
			const auto it = a_roles.find(a_name);
			return it == a_roles.end() ? nullptr : it->second;
		}

		struct Arranged
		{
			std::vector<RE::Actor*> actors;
			std::string             why;
		};

		// The actor order for a new thread, one rule for every story (CheckCore.seatOrder, tools/test-seating.js). Of the
		// permutations of the given order (index permutations from the identity; more than 8 actors keep the given
		// order), those that fit the pairing and the start scene's slots (types; sexes while OStim's "intended sex only"
		// is on, else a sex fit is only preferred), ranked by:
		//   1. setup.dominant's actors on the first scene's dominant slots, the others off them (most matches),
		//   2. setup.positions kept (most of its actors in their slot),
		//   3. the given order (the first permutation).
		// Then OStim itself is asked, best first, whether the order fulfils the start scene (Scene::FulfilsStart: its
		// actor requirements too) for new threads. Migration keeps the arrangement but OStim picks its own opening.
		Arranged Arrange(const Loaded& a_st, const std::string& a_id, const json& a_sc, const RoleMap& a_roles, const std::vector<RE::Actor*>& a_actors,
			const Slots& a_pairing, const Slots* a_first, const std::string& a_start, const WhoMap& a_who, bool a_loose, bool a_checkStart,
			bool a_inCurrentThread = false)
		{
			const auto n = a_actors.size();
			const auto setup = a_sc.contains("setup") && a_sc["setup"].is_object() ? a_sc["setup"] : json::object();
			std::set<RE::Actor*>    doms;
			std::vector<RE::Actor*> pinned;
			if (setup.contains("dominant") && setup["dominant"].is_array())
				for (const auto& r : setup["dominant"])
					if (const auto a = r.is_string() ? RoleActor(r.get<std::string>(), a_roles) : nullptr; a && std::ranges::find(a_actors, a) != a_actors.end()) doms.insert(a);
			if (setup.contains("positions") && setup["positions"].is_array())
				for (const auto& r : setup["positions"])
					if (const auto a = r.is_string() ? RoleActor(r.get<std::string>(), a_roles) : nullptr;
						a && std::ranges::find(a_actors, a) != a_actors.end() && std::ranges::find(pinned, a) == pinned.end())
						pinned.push_back(a);
			const auto  ds = a_st.domSlots.find(a_id);
			const auto* dom = !doms.empty() && ds != a_st.domSlots.end() && ds->second.size() == n ? &ds->second : nullptr;
			const bool  sexOnly = Scene::IntendedSexOnly();
			const bool  scene = a_first && a_first->size() == n;

			struct Cand
			{
				std::vector<RE::Actor*> actors;
				int                     sexFit, dom, kept;
				std::size_t             rank;
			};
			std::vector<Cand>        cands;
			std::vector<std::size_t> idx(n);
			std::iota(idx.begin(), idx.end(), std::size_t{ 0 });
			std::size_t rank = 0;
			do {
				const auto r = rank++;
				std::vector<RE::Actor*> t;
				for (const auto i : idx) t.push_back(a_actors[i]);
				if (!a_pairing.empty() && !Fits(a_pairing, t, a_who, a_loose)) continue;
				int sexFit = 1;
				if (scene) {
					if (!TypesFit(*a_first, t, a_who)) continue;
					sexFit = Fits(*a_first, t, a_who, a_loose) ? 1 : 0;
					if (!sexFit && sexOnly) continue;
				}
				int d = 0, k = 0;
				if (dom)
					for (std::size_t i = 0; i < n; ++i) d += doms.contains(t[i]) == (*dom)[i];
				for (std::size_t i = 0; i < pinned.size() && i < n; ++i) k += t[i] == pinned[i];
				cands.push_back({ std::move(t), sexFit, d, k, r });
			} while (n <= 8 && std::next_permutation(idx.begin(), idx.end()));
			if (cands.empty()) return { {}, "sexes" };
			std::ranges::sort(cands, [](const Cand& a, const Cand& b) {
				if (a.sexFit != b.sexFit) return a.sexFit > b.sexFit;
				if (a.dom != b.dom) return a.dom > b.dom;
				if (a.kept != b.kept) return a.kept > b.kept;
				return a.rank < b.rank;
			});
			for (const auto& c : cands) {
				if (OpeningCandidateFits(a_inCurrentThread, c.actors == a_actors,
						[&] { return a_checkStart ? Scene::FulfilsStart(c.actors, a_start) : std::optional<bool>{}; })) {
					if (dom && static_cast<std::size_t>(c.dom) < n)
						logger::info("script {}: {} of {} actors sit in a slot that matches their dom / sub (no order that fits allows more)", a_id, c.dom, n);
					return { c.actors, "" };
				}
			}
			if (a_inCurrentThread) return { {}, "placement" };
			logger::warn("script {}: OStim says no order of these actors fulfils the start scene {} (its actor requirements): it would drop it", a_id, a_start);
			return { {}, "requirements" };
		}

		struct Eval
		{
			std::string             why;
			int                     stage = -1;   // how far the version got: cast 0, actors 1, sexes 2, the rest 3, ok 4
			std::vector<RE::Actor*> actors;
			RoleMap                 roles;
		};

		enum class CastUse { Running, Starting, JoinInput, Joined };

		// a_seatRole (a swap's next story, SceneSwap.cpp): that role is bound to a_given's actor for it, outside the slots:
		// the actor sits in the seat thread, so it is neither bound among a_actors nor counted in the pairing (B5)
		Eval Evaluate(const Loaded& a_st, const std::string& a_id, const std::vector<RE::Actor*>& a_actors, const WhoMap& a_who, CastUse a_use, bool a_loose,
			const RoleMap* a_given, bool a_replay = false, const std::string* a_seatRole = nullptr)
		{
			if (!a_st.all.contains(a_id)) return { "unknown-script", 0, {}, {} };
			const auto& sc = a_st.all[a_id];
			const bool starting = a_use == CastUse::Starting;
			const bool arrange = starting || a_use == CastUse::JoinInput;
			const bool joining = a_use == CastUse::JoinInput || a_use == CastUse::Joined;
			const bool watch = sc.contains("watch") && sc["watch"].is_boolean() && sc["watch"].get<bool>();
			if (watch) {
				if (joining) return { "watch", 0, {}, {} };
				if (std::ranges::any_of(a_actors, [](const RE::Actor* a) { return a && a->IsPlayerRef(); })) return { "cast", 0, {}, {} };
			}
			const auto  off = a_st.off.find(a_id);
			if (off != a_st.off.end() && off->second == "invalid") return { "invalid", 3, {}, {} };
			RoleMap roles;
			// a binding made before (StartScript's, for the same actors): kept, so each role keeps its actor
			const bool given = a_given && std::ranges::all_of(*a_given, [&](const auto& kv) { return kv.second && std::ranges::find(a_actors, kv.second) != a_actors.end(); });
			auto castIds = CastIds(a_st, a_id, sc);
			RE::Actor* seated = nullptr;
			if (a_seatRole) {
				const auto it = a_given ? a_given->find(*a_seatRole) : RoleMap::const_iterator{};
				seated = a_given && it != a_given->end() ? it->second : nullptr;
				if (!seated || std::ranges::find(castIds, *a_seatRole) == castIds.end()) return { "seat", 0, {}, {} };
				std::erase(castIds, *a_seatRole);
			}
			if (given && !joining) roles = *a_given;
			else if (!BindIn(castIds, sc, a_actors, roles, joining ? a_given : nullptr)) return { "cast", 0, {}, {} };
			if (seated) roles[*a_seatRole] = seated;
			const auto p = PairingOf(sc);
			const auto fs = a_st.firstSlots.find(a_id);
			const Slots* first = fs == a_st.firstSlots.end() ? nullptr : &fs->second;
			const auto start = StartSceneOf(a_st, a_id);
			if (!p.empty() && a_actors.size() != p.size()) return { "actors", 1, {}, {} };
			if (p.empty()) {
				// no pairing: the start scene's actor count is the story's (a solo scene: the player alone). OStim can't start
				// or move a thread with another count, so it isn't offered there either (Offers, Play)
				std::size_t want = first ? first->size() : 0;
				if (!want)
					if (const auto types = Scenes::SlotTypes(start)) want = types->size();
				if (want && want != a_actors.size()) return { "actors", 1, {}, {} };
			}
			auto ordered = a_actors;
			if (arrange) {
				auto ar = Arrange(a_st, a_id, sc, roles, a_actors, p, first, start, a_who, a_loose, starting);
				if (!ar.why.empty()) return { ar.why, 2, {}, {} };
				ordered = std::move(ar.actors);
			} else if (!p.empty() && !Fits(p, ordered, a_who, a_loose)) {
				return { "sexes", 2, {}, {} };   // a running scene: OStim's slot order
			}
			if (a_use == CastUse::Joined && first &&
				(!TypesFit(*first, ordered, a_who) || (Scene::IntendedSexOnly() && !Fits(*first, ordered, a_who, a_loose))))
				return { "sexes", 2, {}, {} };
			if (off != a_st.off.end()) return { off->second, 3, {}, {} };
			// A new thread needs the resolved opening. Existing threads with a pairing also need the slot check.
			if ((!p.empty() || starting || joining) && !a_st.pairsChecked) return { "pending", 3, {}, {} };
			// a new thread can't take an actor that is already in an OStim thread (OStim would refuse the start)
			if (starting)
				for (const auto a : a_actors)
					if (Scene::InAnyThread(a)) {
						logger::debug("start {}: OStim reports actor {:08X} in a thread", a_id, a->GetFormID());
						return { "busy", 3, {}, {} };
					}
			// a watch story: the player is not in the thread, but watches and may join: no thread of theirs runs, and the
			// cast is in the player's cell (OStim ends an NPC thread whose scene the player has left)
			if (starting && watch) {
				if (Scene::PlayerThreadRunning()) {
					logger::debug("start {}: another scene owns the overlay or OStim's player thread is active", a_id);
					return { "busy", 3, {}, {} };
				}
				const auto pc = RE::PlayerCharacter::GetSingleton();
				const auto cell = pc ? pc->GetParentCell() : nullptr;
				for (const auto a : a_actors)
					if (!cell || a->GetParentCell() != cell) return { "cell", 3, {}, {} };
			}
			if (!a_replay)
				if (auto why = RequiresWhy(sc.value("requires", json()), sc.value("cast", json::object()), roles); !why.empty())
					return { why, 3, {}, {} };
			return { "", 4, std::move(ordered), std::move(roles) };
		}

		Eval EvaluateSoloSource(const Loaded& a_st, const std::string& a_id, const std::vector<RE::Actor*>& a_actors,
			const WhoMap& a_who, bool a_loose)
		{
			// The creature's type can disappear with its animation pack. Only infer it for the named cast member.
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto& sc = a_st.all[a_id];
			auto who = a_who;
			if (a_actors.size() == 2 && who.contains(player)) {
				auto* partner = a_actors[a_actors[0] == player ? 1 : 0];
				if (auto it = who.find(partner); it != who.end() && it->second.type.empty()) {
					RoleMap roles;
					if (BindIn(CastIds(a_st, a_id, sc), sc, a_actors, roles) &&
						std::ranges::any_of(roles, [&](const auto& r) {
							return r.second == partner && !StrOf(sc["cast"][r.first], "id").empty();
						})) {
						const auto pairing = PairingOf(sc);
						it->second.type = std::ranges::find_if(pairing, [](const Slot& x) { return x.type != "npc"; })->type;
					}
				}
			}
			return Evaluate(a_st, a_id, a_actors, who, CastUse::Starting, a_loose, nullptr);
		}

		bool SameActors(const std::vector<RE::Actor*>& a_a, const std::vector<RE::Actor*>& a_b)
		{
			return a_a.size() == a_b.size() && std::ranges::all_of(a_a, [&](RE::Actor* x) { return std::ranges::find(a_b, x) != a_b.end(); });
		}
	}

	namespace
	{
		// The detail of the last new-thread Choose refused for "sexes" or "requirements", per asked id (resolved), until a
		// refusal reports it (ReportRefusal) or a later Choose for that id passes. CheckScript is polled by mods, so
		// the check itself prints nothing.
		struct Refusal
		{
			std::string              why, brief;
			std::vector<std::string> lines;
		};
		std::mutex                      g_refusalLock;
		std::map<std::string, Refusal> g_refusals;

		std::string NameOf(RE::Actor* a_actor)
		{
			if (!a_actor) return "None";
			const char* n = a_actor->GetDisplayFullName();
			std::string name = n && *n ? n : fmt::format("{:08X}", a_actor->GetFormID());
			return a_actor->IsPlayerRef() ? name + " [player]" : name;
		}

		// What OStim VN can tell of why no order of a_actors starts a_version (CheckCore order: the pairing, then the
		// start scene's slots). Only what was checked is claimed; a requirement the DLL can't read is "not checked".
		Refusal Diagnose(const Loaded& a_st, const std::string& a_asked, const std::string& a_version, const std::vector<RE::Actor*>& a_actors,
			const WhoMap& a_who, const std::string& a_why)
		{
			Refusal out{ a_why, {}, {} };
			const auto& sc = a_st.all[a_version];
			const auto  start = StartSceneOf(a_st, a_version);
			std::vector<std::string> names;
			std::vector<RefusalDetail::Actor> actors;
			for (const auto a : a_actors) {
				names.push_back(NameOf(a));
				const auto it = a_who.find(a);
				actors.push_back({ NameOf(a), it != a_who.end() ? it->second.type : std::string(), it != a_who.end() ? it->second.sex : 'M', {} });
			}
			const auto story = a_version == a_asked ? "'" + a_version + "'" : "'" + a_asked + "' (version '" + a_version + "')";
			out.lines.push_back(fmt::format("{} can't start with {}: {}", story, RefusalDetail::Join(names), a_why));
			const bool sexOnly = Scene::IntendedSexOnly();
			const bool free = Scene::UnrestrictedNavigation();
			RefusalDetail::Result r;
			// "sexes" from the story's own pairing (the types and sexes it is written for)
			const auto pairing = PairingOf(sc);
			bool       pairingFails = false;
			std::vector<RefusalDetail::Slot> pslots;
			if (a_why == "sexes" && !pairing.empty()) {
				for (const auto& p : pairing) pslots.push_back({ p.type, p.sex, {} });
				std::vector<std::vector<RefusalDetail::Check>> checks;
				if (pslots.size() == actors.size()) {
					for (const auto& s : pslots) {
						auto& row = checks.emplace_back();
						for (const auto& a : actors) row.push_back(RefusalDetail::CheckOne(s, a, { true, false }));
					}
					pairingFails = !RefusalDetail::Assignable(checks, true);
				} else pairingFails = true;
			}
			const auto sceneName = Scene::SceneName(start);
			if (pairingFails) {
				out.lines.push_back("The story's pairing (the types and sexes it is written for) doesn't take these actors:");
				r = RefusalDetail::Diagnose(pslots, actors, { true, false }, "pairing slot", "", false);
			} else if (const auto needs = Scenes::SlotNeedsOf(start); needs) {
				std::set<std::string> reqs;
				std::vector<RefusalDetail::Slot> slots;
				for (const auto& n : *needs) {
					slots.push_back({ n.type, n.sex, n.requirements });
					reqs.insert(n.requirements.begin(), n.requirements.end());
				}
				for (std::size_t i = 0; i < a_actors.size(); ++i)
					for (const auto& q : reqs) actors[i].meets[q] = Scenes::ActorMeets(a_actors[i], q);
				out.lines.push_back(fmt::format("Start scene {}{}. OStim: intended sex only {}{}", start, sceneName.empty() ? "" : " ('" + sceneName + "')",
					sexOnly ? "on" : "off", free ? ", unrestricted navigation on (only types count)" : ""));
				r = RefusalDetail::Diagnose(slots, actors, { sexOnly && !free, !free }, "slot", start, a_why == "requirements");
			} else {
				out.lines.push_back(fmt::format("Start scene {}: OStim VN can't read its slots (no scene file, or the scene files are not read yet)", start));
				r.lines.push_back("Actors: " + RefusalDetail::Join(names));
				r.brief = a_why == "requirements" ? "OStim refused " + start + " (its own actor check)" : "the actors don't fit " + start;
				r.lines.push_back("=> " + r.brief);
			}
			out.lines.insert(out.lines.end(), r.lines.begin(), r.lines.end());
			out.brief = std::move(r.brief);
			return out;
		}

		void NoteRefusal(const Loaded& a_st, const std::string& a_asked, const std::string& a_version, const std::vector<RE::Actor*>& a_actors,
			const WhoMap& a_who, const std::string& a_why)
		{
			if (a_why != "sexes" && a_why != "requirements") {
				std::scoped_lock l(g_refusalLock);
				if (a_why.empty()) g_refusals.erase(a_asked);
				return;
			}
			auto r = Diagnose(a_st, a_asked, a_version, a_actors, a_who, a_why);
			std::scoped_lock l(g_refusalLock);
			if (g_refusals.size() > 64) g_refusals.clear();
			g_refusals[a_asked] = std::move(r);
		}
	}

	std::string ReportRefusal(const std::string& a_id, const std::string& a_why, bool a_console)
	{
		if (a_why != "sexes" && a_why != "requirements") return {};
		Refusal r;
		try {
			const auto key = State()->ids.Resolve(a_id);
			std::scoped_lock l(g_refusalLock);
			const auto it = g_refusals.find(key);
			if (it == g_refusals.end() || it->second.why != a_why) return {};
			r = std::move(it->second);
			g_refusals.erase(it);
		} catch (const std::exception& e) {
			logger::error("refusal of {}: {}", a_id, e.what());
			return {};
		}
		for (const auto& line : r.lines) logger::warn("refusal: {}", line);
		if (a_console)
			if (const auto tasks = SKSE::GetTaskInterface())
				tasks->AddTask([lines = r.lines] {
					if (const auto con = RE::ConsoleLog::GetSingleton())
						for (const auto& line : lines) con->Print("OStim VN: %s", line.c_str());
				});
		return r.brief;
	}

	static Pick ChooseFor(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, CastUse a_use, const RoleMap* a_roles,
		const std::set<std::string>* a_except, bool a_exactVersion = false)
	{
		try {
			const bool starting = a_use == CastUse::Starting;
			const auto st = State();
			const auto id = st->ids.Resolve(a_id);
			const auto sc = st->all.find(id);
			if (sc == st->all.end()) return { "", {}, "unknown-script", {} };
			std::vector<std::string> cands{ id };
			if (!a_exactVersion && !sc->contains("versionOf")) {   // a version asked by its own id: only that one
				if (const auto g = st->groups.find(id); g != st->groups.end()) cands = g->second;
			}
			std::set<std::string> except;
			if (a_except) {
				for (const auto& v : *a_except) except.insert(st->ids.Resolve(v));
				std::erase_if(cands, [&](const std::string& c) { return except.contains(c); });
			}
			Eval        best;
			std::string bestId;   // the version that gave best's reason
			const auto who = WhoOf(a_actors);   // types and sexes, once (perk conditions per actor)
			// each version in file order, tried in full (every order of the actors, for a new thread) before the next. First
			// with the game sexes; then, when an actor may take either sex's slot in OStim (futa), with that too.
			const bool both = std::ranges::any_of(who, [](const auto& w) { return w.second.sex == 'B'; });
			const auto remember = [&](const std::string& id, Eval e) {
				Pick pick{ id, std::move(e.actors), "", std::move(e.roles) };
				if (starting) {
					std::scoped_lock l(g_pickLock);
					g_lastPicks[id] = { LoadGeneration(), pick };
				}
				return pick;
			};
			std::vector<std::string> solo;
			for (int loose = 0; loose < (both ? 2 : 1); ++loose) {
				for (const auto& c : cands) {
					auto e = Evaluate(*st, c, a_actors, who, a_use, loose == 1, a_roles);
					const auto fallback = st->soloFallbacks.find(c);
					if (starting && !a_roles && fallback != st->soloFallbacks.end() && a_actors.size() == 2) {
						e = EvaluateSoloSource(*st, c, a_actors, who, loose == 1);
						if (e.why.empty()) {
							if (!except.contains(fallback->second) &&
								!StartSceneOf(*st, fallback->second).empty() &&
								std::ranges::find(solo, fallback->second) == solo.end())
								solo.push_back(fallback->second);
							e = { "scenes", 3, {}, {} };
						}
					}
					if (e.why.empty()) {
						if (starting) NoteRefusal(*st, id, c, a_actors, who, "");
						return remember(c, std::move(e));
					}
					if (e.stage > best.stage) {
						best = std::move(e);
						bestId = c;
					}
				}
			}
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (who.contains(player))
				for (const auto& c : solo) {
					auto e = Evaluate(*st, c, { player }, who, CastUse::Starting, both, nullptr);
					if (e.why.empty()) return remember(c, std::move(e));
				}
			if (starting && !bestId.empty()) NoteRefusal(*st, id, bestId, a_actors, who, best.why);
			return { "", {}, best.why.empty() ? std::string("unknown-script") : best.why, {} };
		} catch (const std::exception& e) {
			logger::error("script {}: {} (a field of an unexpected type?): it can't play", a_id, e.what());
			return { "", {}, "invalid", {} };
		}
	}

	Pick Choose(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, bool a_newThread, const RoleMap* a_roles,
		const std::set<std::string>* a_except)
	{
		return ChooseFor(a_id, a_actors, a_newThread ? CastUse::Starting : CastUse::Running, a_roles, a_except);
	}

	Pick ArrangeJoin(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, const RoleMap& a_roles,
		const std::set<std::string>& a_tried)
	{
		return ChooseFor(a_id, a_actors, CastUse::JoinInput, &a_roles, &a_tried);
	}

	Pick CheckJoinVersion(const std::string& a_version, const std::vector<RE::Actor*>& a_actors, const RoleMap* a_roles)
	{
		return ChooseFor(a_version, a_actors, CastUse::Joined, a_roles, nullptr, true);
	}

	Pick CheckSwap(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, const RoleMap& a_roles, RE::Actor* a_seated,
		bool a_arrange, bool a_exactVersion)
	{
		try {
			const auto st = State();
			const auto id = st->ids.Resolve(a_id);
			const auto sc = st->all.find(id);
			if (sc == st->all.end()) return { "", {}, "unknown-script", {} };
			std::vector<std::string> cands{ id };
			if (!a_exactVersion && !sc->contains("versionOf"))
				if (const auto g = st->groups.find(id); g != st->groups.end()) cands = g->second;
			const auto who = WhoOf(a_actors);
			const bool both = std::ranges::any_of(who, [](const auto& w) { return w.second.sex == 'B'; });
			Eval best;
			for (int loose = 0; loose < (both ? 2 : 1); ++loose) {
				for (const auto& c : cands) {
					// the version's own seat role (setup.seat.who) takes the actor who leaves for the seat
					const auto& v = st->all[c];
					const auto setup = v.contains("setup") && v["setup"].is_object() ? v["setup"] : json::object();
					const auto seat = setup.contains("seat") && setup["seat"].is_object() ? setup["seat"] : json::object();
					const auto role = StrOf(seat, "who");
					Eval e;
					if (role.empty() || role == "player") e = { "seat", 0, {}, {} };
					else {
						RoleMap given = a_roles;
						std::erase_if(given, [&](const auto& kv) { return kv.second == a_seated; });
						given[role] = a_seated;
						e = Evaluate(*st, c, a_actors, who, a_arrange ? CastUse::JoinInput : CastUse::Joined, loose == 1, &given, false, &role);
					}
					if (e.why.empty()) return { c, std::move(e.actors), "", std::move(e.roles) };
					if (e.stage > best.stage) best = std::move(e);
				}
			}
			return { "", {}, best.why.empty() ? std::string("unknown-script") : best.why, {} };
		} catch (const std::exception& e) {
			logger::error("script {}: {} (a field of an unexpected type?): it can't play", a_id, e.what());
			return { "", {}, "invalid", {} };
		}
	}

	std::string CheckReplay(const std::string& a_id, const std::vector<RE::Actor*>& a_actors,
		const RoleMap& a_roles)
	{
		const auto st = State();
		const auto who = WhoOf(a_actors);
		// The running thread keeps its exact version, role binding and slot order.
		const auto e = Evaluate(*st, a_id, a_actors, who, CastUse::Running, true, &a_roles, true);
		if (!e.why.empty()) return e.why;
		const auto& sc = st->all[a_id];
		const auto fs = st->firstSlots.find(a_id);
		const auto* first = fs == st->firstSlots.end() ? nullptr : &fs->second;
		return Arrange(*st, a_id, sc, a_roles, a_actors, PairingOf(sc), first, StartSceneOf(*st, a_id), who, true, false, true).why;
	}

	std::optional<Pick> LastPick(const std::string& a_version)
	{
		const auto id = CanonicalId(a_version);
		std::scoped_lock l(g_pickLock);
		const auto it = g_lastPicks.find(id);
		if (it == g_lastPicks.end() || it->second.first != LoadGeneration()) return std::nullopt;
		return it->second.second;
	}

	std::map<std::string, RE::Actor*> Roles(const std::string& a_id, const std::vector<RE::Actor*>& a_actors)
	{
		std::map<std::string, RE::Actor*> out;
		try {
			const auto st = State();
			const auto id = st->ids.Resolve(a_id);
			if (const auto sc = st->all.find(id); sc != st->all.end()) BindIn(CastIds(*st, id, *sc), *sc, a_actors, out);
		} catch (const std::exception& e) {
			logger::error("script {}: binding the cast: {}", a_id, e.what());
		}
		return out;
	}

	std::string Check(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, bool a_newThread)
	{
		return Choose(a_id, a_actors, a_newThread).why;
	}

	std::string CheckVersion(const std::string& a_versionId, const std::vector<RE::Actor*>& a_actors)
	{
		try {
			const auto st = State();
			return Evaluate(*st, st->ids.Resolve(a_versionId), a_actors, WhoOf(a_actors), CastUse::Running, true, nullptr).why;   // OStim has seated them: its sex rule
		} catch (const std::exception& e) {
			logger::error("script {}: {}", a_versionId, e.what());
			return "invalid";
		}
	}

	// the story versions with trigger "scene" whose start scene this is: per story the first version (file order) that
	// fits these actors AND starts here; of those, the one with the highest priority
	Pick AutoFor(const std::string& a_sceneId, const std::vector<RE::Actor*>& a_actors)
	{
		if (a_sceneId.empty()) return {};
		try {
			const auto st = State();
			const auto who = WhoOf(a_actors);
			const bool both = std::ranges::any_of(who, [](const auto& w) { return w.second.sex == 'B'; });
			Pick       best;
			double     bestPriority = -1e9;
			for (const auto& [main, list] : st->groups) {
				for (const auto& v : list) {
					const auto t = Triggers(st->all[v]);
					if (std::ranges::find(t, "scene") == t.end() || Lower(StartSceneOf(*st, v)) != Lower(a_sceneId)) continue;
					Eval e;
					for (int loose = 0; loose < (both ? 2 : 1); ++loose) {
						e = Evaluate(*st, v, a_actors, who, CastUse::Running, loose == 1, nullptr);
						if (e.why.empty()) break;
					}
					if (!e.why.empty()) continue;
					if (const auto pr = NumOf(st->all[v], "priority", 0.0); pr > bestPriority) {
						bestPriority = pr;
						best = { v, std::move(e.actors), "", std::move(e.roles) };
					}
					break;   // this story's first version that fits and starts here
				}
			}
			return best;
		} catch (const std::exception& e) {
			logger::error("scene {}: picking a story: {}", a_sceneId, e.what());
			return {};
		}
	}

	json Offers(const std::vector<RE::Actor*>& a_actors)
	{
		json out = json::array();
		try {
			const auto st = State();
			std::vector<std::pair<double, json>> list;
			for (const auto& [main, versions] : st->groups) {
				const auto& sc = st->all[main];
				const auto  t = Triggers(sc);
				if (std::ranges::find(t, "manual") == t.end() || !Check(main, a_actors).empty()) continue;
				list.push_back({ NumOf(sc, "priority", 0.0), json{ { "id", main }, { "title", sc.contains("title") ? sc["title"] : json(main) } } });
			}
			std::ranges::stable_sort(list, [](const auto& a, const auto& b) { return a.first > b.first; });
			for (auto& [p, o] : list) out.push_back(std::move(o));
		} catch (const std::exception& e) {
			logger::error("offers: {}", e.what());
		}
		return out;
	}

	std::vector<RE::Actor*> Order(const std::string& a_id, const std::vector<RE::Actor*>& a_actors)
	{
		auto pick = Choose(a_id, a_actors, true);
		if (!pick.actors.empty() || a_actors.size() != 2) return pick.actors;
		// Papyrus orders the chosen version by its own id, after checking its required furniture.
		const auto st = State();
		const auto who = WhoOf(a_actors);
		const auto player = RE::PlayerCharacter::GetSingleton();
		const auto id = st->ids.Resolve(a_id);
		if (!who.contains(player) || StartSceneOf(*st, id).empty()) return {};
		for (const auto& [source, solo] : st->soloFallbacks)
			if (solo == id && EvaluateSoloSource(*st, source, a_actors, who, true).why.empty())
				return Choose(id, { player }, true).actors;
		return {};
	}

	std::vector<RE::Actor*> Dominant(const std::string& a_id, const std::vector<RE::Actor*>& a_actors)
	{
		std::vector<RE::Actor*> out;
		try {
			const auto sc = Get(a_id);
			if (!sc.is_object() || !sc.contains("setup") || !sc["setup"].is_object()) return out;
			const auto& setup = sc["setup"];
			if (!setup.contains("dominant") || !setup["dominant"].is_array()) return out;
			// the binding the order was made with (OrderActors, the same actors), so the dominant roles are the same actors
			std::map<std::string, RE::Actor*> roles;
			if (const auto last = LastPick(a_id); last && SameActors(last->actors, a_actors)) roles = last->roles;
			else roles = Roles(a_id, a_actors);
			for (const auto& r : setup["dominant"])
				if (const auto a = r.is_string() ? RoleActor(r.get<std::string>(), roles) : nullptr; a && std::ranges::find(out, a) == out.end()) out.push_back(a);
		} catch (const std::exception& e) {
			logger::error("script {}: setup.dominant: {}", a_id, e.what());
		}
		return out;
	}

	json Setup(const std::string& a_id)
	{
		const auto sc = Get(a_id);
		return sc.is_object() && sc.contains("setup") && sc["setup"].is_object() ? sc["setup"] : json::object();
	}
}
