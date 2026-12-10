// Quests (QuestsInternal.h has the whole picture): quest state. Stages and objectives, startsAfter, the gates of
// flag conditions, cooldowns, affection, the end effects of a start, perks and powers, and the dev console setup.
#include "QuestsInternal.h"

namespace OSV::Quests
{
	namespace
	{
		std::atomic<bool>           g_gatesQueued{ false };

		// Papyrus Quest.<fn>(args) on a quest of the plugin. A quest without scripts has no bound object yet: packing the
		// form into a Variable binds the game's own "Quest" object to it, as for any form a native hands to Papyrus.
		template <class... Args>
		bool CallQuest(RE::TESQuest* a_quest, const char* a_fn, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_quest) return false;
			Var v;
			v.Pack(a_quest);
			auto obj = v.GetObject();
			if (!obj) return false;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback(nullptr) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);   // by value: FunctionArguments needs plain types, not references
			return vm->DispatchMethodCall(obj, a_fn, args, cb);
		}

		void SetStage(RE::TESQuest* a_quest, std::uint16_t a_stage, const std::string& a_why)
		{
			if (!a_quest) return;
			logger::info("quests: {} stage {} ({})", a_quest->GetFormEditorID(), a_stage, a_why);
			if (!CallQuest(a_quest, "SetStage", static_cast<std::int32_t>(a_stage))) {
				logger::warn("quests: Quest.SetStage could not be called on {}; setting the stage directly", a_quest->GetFormEditorID());
				a_quest->SetStage(a_stage);
			}
		}

		// the rule QuestCore.objectiveState mirrors (view/dev/studio/js/quest-core.js): shown from its stage on, done once
		// the quest reaches a later stage of its own or completes
		enum class Want { kHidden, kShown, kDone };
		Want WantOf(const QuestDef& a_q, std::uint16_t a_stage, std::uint16_t a_objStage, bool a_completed)
		{
			if (a_stage < a_objStage) return Want::kHidden;
			const auto later = std::ranges::find_if(a_q.stages, [&](std::uint16_t s) { return s > a_objStage; });
			if (a_completed || (later != a_q.stages.end() && a_stage >= *later)) return Want::kDone;
			return Want::kShown;
		}
	}

	namespace detail
	{
		// a quest runs (Papyrus IsRunning): its enabled flag. CommonLib's TESQuest::IsRunning() is true for a quest that
		// never started (it only checks that the quest isn't stopping), so it can't tell "not started" from "running"
		bool Running(const RE::TESQuest* a_q)
		{
			return a_q && a_q->IsEnabled() && !a_q->IsStopping();
		}
	}

	namespace
	{
		void SyncPowers(const QuestDef& a_def);
	}

	namespace detail
	{
		void Sync(const QuestDef& a_def)
		{
			SyncPowers(a_def);
			const auto q = RE::TESForm::LookupByID<RE::TESQuest>(a_def.form);
			if (!q || !Running(q)) return;
			auto stage = q->GetCurrentStageID();
			// a quest that runs without its start-up stage (the plugin added to a save, or the stage did not run)
			if (stage == 0 && a_def.startsWithGame && !a_def.stages.empty() && !q->IsCompleted()) {
				SetStage(q, a_def.stages.front(), "start-up stage");
				return;   // the stage event syncs the objectives
			}
			const bool done = q->IsCompleted();
			for (const auto& o : a_def.objectives) {
				RE::BGSQuestObjective* obj = nullptr;
				for (const auto x : q->objectives)
					if (x && x->index == o.index) obj = x;
				if (!obj) continue;
				const auto state = obj->state.get();
				const auto want = WantOf(a_def, stage, o.stage, done);
				if (want == Want::kShown && state == RE::QUEST_OBJECTIVE_STATE::kDormant)
					CallQuest(q, "SetObjectiveDisplayed", static_cast<std::int32_t>(o.index), true, false);
				else if (want == Want::kDone && state == RE::QUEST_OBJECTIVE_STATE::kDisplayed)
					CallQuest(q, "SetObjectiveCompleted", static_cast<std::int32_t>(o.index), true);
			}
		}

		// "Plugin.esp|0376E9" -> the runtime form id, or 0
		RE::FormID ResolveId(const std::string& a_id)
		{
			const auto bar = a_id.find('|');
			return bar == std::string::npos ? 0 : Resolve(a_id.substr(bar + 1), a_id.substr(0, bar));
		}

		// a quest with startsAfter: it starts at its first stage once every quest it names is at its stage, and only
		// once (not while it runs, not after it ran)
		void CheckAfter(const QuestDef& a_def)
		{
			if (a_def.after.empty() || a_def.stages.empty()) return;
			const auto q = RE::TESForm::LookupByID<RE::TESQuest>(a_def.form);
			if (!q || Running(q) || q->IsCompleted() || q->GetCurrentStageID() != 0) return;
			std::string why;
			for (const auto& [id, cmps] : a_def.after) {
				const auto other = RE::TESForm::LookupByID<RE::TESQuest>(id);
				if (!other) return;
				const auto stage = static_cast<std::int32_t>(other->GetCurrentStageID());
				for (const auto& c : cmps.is_array() ? cmps : json::array({ cmps }))
					if (!Compare(stage, c)) return;
				why += (why.empty() ? "" : ", ") + std::string(other->GetFormEditorID()) + " at stage " + std::to_string(stage);
			}
			SetStage(q, a_def.stages.front(), "starts after " + why);
		}
	}

	namespace
	{
		// onEnd.globals: { "<plugin>|<6 hex>": 5 | "+1" | "-1" | "days+3" }
		void SetGlobals(const json& a_globals, const std::string& a_who)
		{
			for (const auto& [id, v] : a_globals.items()) {
				const auto g = RE::TESForm::LookupByID<RE::TESGlobal>(ResolveId(id));
				if (!g) {
					logger::warn("quests: start '{}': global {} is not in the game (is its mod enabled?)", a_who, id);
					continue;
				}
				float to = g->value;
				if (v.is_number()) to = v.get<float>();
				else if (v.is_string()) {
					auto s = v.get<std::string>();
					std::erase_if(s, [](unsigned char c) { return std::isspace(c); });
					float base = g->value;
					if (s.rfind("days", 0) == 0) {
						const auto cal = RE::Calendar::GetSingleton();
						base = cal ? cal->GetDaysPassed() : 0.0f;
						s = s.substr(4);
					}
					try {
						to = base + std::stof(s);
					} catch (...) {
						logger::warn("quests: start '{}': global {}: '{}' is not a change", a_who, id, v.get<std::string>());
						continue;
					}
				}
				logger::info("quests: start '{}': global {} {} -> {}", a_who, id, g->value, to);
				g->value = to;
			}
		}
	}

	namespace detail
	{
		void RefreshGates()
		{
			g_gatesQueued = false;
			const auto d = Snapshot();
			for (const auto& [_, s] : d->starts) {
				if (!s.gate) continue;
				const auto g = RE::TESForm::LookupByID<RE::TESGlobal>(s.gate);
				if (!g) continue;
				bool pass = true;
				for (const auto& [k, c] : s.flags.items())
					if (!Compare(Scripts::GetFlag(k), c)) pass = false;
				const float v = pass ? 1.0f : 0.0f;
				if (g->value != v) {
					g->value = v;
					logger::info("quests: start '{}' ({} / {}): its flag conditions {}", s.id, s.pack, s.quest, pass ? "pass: the line shows" : "fail: the line is hidden");
				}
			}
		}

		// a quest actor of one character, loaded near the player: its placed reference, else the actor of its base NPC
		RE::Actor* ActorOf(const std::string& a_pack, const std::string& a_key)
		{
			if (const auto summoned = Summon::Named(a_pack, a_key)) return summoned;
			const auto d = Snapshot();
			const auto npcDef = d->npcs.Find(a_pack + ":" + a_key);
			if (!npcDef) return nullptr;
			const auto& id = npcDef->ref.empty() ? npcDef->id : npcDef->ref;
			const auto bar = id.find('|');
			if (bar == std::string::npos) return nullptr;
			const auto base = RE::TESForm::LookupByID(Resolve(id.substr(bar + 1), id.substr(0, bar)));
			if (!base) return nullptr;
			if (const auto a = base->As<RE::Actor>()) return a;
			const auto npc = base->As<RE::TESNPC>();
			const auto pl = RE::ProcessLists::GetSingleton();
			if (!npc || !pl) return nullptr;
			for (auto& h : pl->highActorHandles)
				if (const auto a = h.get().get(); a && a->GetActorBase() == npc) return a;
			return nullptr;
		}
	}

	namespace
	{
		// a cooldown ends with the story: the start's global becomes the day it is ready again (its conditions compare
		// it with GameDaysPassed), or never for "once"
		void StartCooldown(const StartDef& a_s)
		{
			if (!a_s.cooldown) return;
			const auto g = RE::TESForm::LookupByID<RE::TESGlobal>(a_s.cooldown);
			const auto cal = RE::Calendar::GetSingleton();
			if (!g || !cal) return;
			g->value = a_s.cooldownHours < 0.0f ? 1.0e9f : cal->GetDaysPassed() + a_s.cooldownHours / 24.0f;
			logger::info("quests: start '{}' ({} / {}): {}", a_s.id, a_s.pack, a_s.quest,
				a_s.cooldownHours < 0.0f ? std::string("only once: it won't show again") : fmt::format("rests until day {:.2f}", g->value));
		}

		constexpr std::int32_t kAffectionMax = 100;
		const char* RankWords(std::int32_t a_rank)
		{
			switch (a_rank) {
			case 1: return "your friend";
			case 2: return "your confidant";
			case 3: return "your ally";
			case 4: return "your lover";
			default: return "an acquaintance";
			}
		}

		// the vanilla relationship rank follows the affection: raised to the rank the value reaches; lowered only when
		// the author allows it (another mod or the game may have set a higher one)
		void FollowRelationship(const AffectionDef& a_def, RE::Actor* a_actor, std::int32_t a_value)
		{
			if (a_def.ranks.empty() || !a_actor) return;
			std::int32_t want = 0;
			for (const auto& [need, rank] : a_def.ranks)
				if (a_value >= need) want = std::max(want, rank);
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return;
			const auto handle = a_actor->GetHandle();
			const auto def = a_def;
			const bool ok = CallMethod(a_actor, "GetRelationshipRank", [handle, def, want](const Var& r) {
				const auto cur = r.IsInt() ? r.GetSInt() : 0;
				const auto a = handle.get();
				const auto player = RE::PlayerCharacter::GetSingleton();
				if (!a || !player || want == cur || (want < cur && !def.lower)) return;
				CallMethod(a.get(), "SetRelationshipRank", nullptr, static_cast<RE::Actor*>(player), want);
				logger::info("quests: {}'s relationship rank with the player: {} -> {}", def.name, cur, want);
				if (!def.quiet && want > cur) Notify(std::string(a->GetDisplayFullName()) + " is " + RankWords(want) + " now.");
			},
				static_cast<RE::Actor*>(pc));
			if (!ok) logger::warn("quests: Actor.GetRelationshipRank could not be called");
		}

		// onEnd.affection: { "<actor key>": "+1" | "-1" | 3 }. The value is the actor's rank in the affection faction (0 to
		// 100; not in it = 0). a_actor: the start's actor (one of "anyone of a kind" too); other keys are found near.
		void ApplyAffection(const StartDef& a_s, const json& a_changes, RE::Actor* a_actor)
		{
			const auto d = Snapshot();
			for (const auto& [k, v] : a_changes.items()) {
				const auto it = d->affection.find(a_s.pack + "|" + k);
				const auto faction = it == d->affection.end() ? nullptr : RE::TESForm::LookupByID<RE::TESFaction>(it->second.faction);
				if (!faction) {
					logger::warn("quests: start '{}': {} has no affection faction in the plugin (export it again)", a_s.id, k);
					continue;
				}
				RE::Actor* who = k == a_s.npc && a_actor ? a_actor : ActorOf(a_s.pack, k);
				if (!who) {
					logger::info("quests: start '{}': {} is not near: affection unchanged", a_s.id, k);
					continue;
				}
				const bool in = who->IsInFaction(faction);
				const std::int32_t was = in ? std::max(0, static_cast<std::int32_t>(who->GetFactionRank(faction, false))) : 0;
				std::int32_t now = was;
				if (v.is_number_integer()) now = v.get<std::int32_t>();
				else if (v.is_string()) {
					try {
						now = was + std::stoi(v.get<std::string>());   // "+1" / "-2"
					} catch (...) {
						continue;
					}
				}
				now = std::clamp(now, 0, kAffectionMax);
				if (!in) who->AddToFaction(faction, static_cast<std::int8_t>(now));
				else if (now != was && !CallMethod(who, "SetFactionRank", nullptr, faction, now)) {
					logger::warn("quests: Actor.SetFactionRank could not be called");
					continue;
				}
				logger::info("quests: start '{}': {}'s affection {} -> {}", a_s.id, who->GetDisplayFullName(), was, now);
				if (now != was && !it->second.quiet) Notify(std::string(who->GetDisplayFullName()) + (now > was ? " liked that." : " didn't like that."));
				FollowRelationship(it->second, who, now);
			}
		}

		// a_actor: the start's actor (the speaker, the one the spell or prompt was on), when known
		// another mod's quest stage after a story: its stage often starts that mod's own OStim scene, which can't start
		// while ours ends, so it waits until the player and the actor are out of every OStim thread (up to 15 s)
		void SetTheirStageSoon(RE::FormID a_quest, std::uint16_t a_stage, RE::ActorHandle a_actor, std::string a_why,
			std::uint64_t a_generation, int a_left = 30)
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto actor = a_actor.get();
			const bool retry = a_left > 0 && ((player && Scene::InAnyThread(player)) || (actor && Scene::InAnyThread(actor.get())));
			// Even when the actors are free, give OStim a moment to finish releasing them.
			auto task = g_events.Guard(a_generation, [a_quest, a_stage, a_actor, why = std::move(a_why), a_generation, a_left, retry]() mutable {
				if (retry) SetTheirStageSoon(a_quest, a_stage, a_actor, std::move(why), a_generation, a_left - 1);
				else SetStage(RE::TESForm::LookupByID<RE::TESQuest>(a_quest), a_stage, why);
			});
			std::thread([retry, task = std::move(task)]() mutable {
				std::this_thread::sleep_for(std::chrono::milliseconds(retry ? 500 : 1000));
				if (const auto tasks = SKSE::GetTaskInterface()) tasks->AddTask(std::move(task));
			}).detach();
		}
	}

	namespace detail
	{
		// a_endBeat: the beat the story ended on; a start's endings[a_endBeat] adds to (and overrides) its onEnd
		json ApplyEnd(const StartDef& a_s, RE::Actor* a_actor, const std::string& a_endBeat)
		{
			const auto d = Snapshot();
			json e = a_s.onEnd.is_object() ? a_s.onEnd : json::object();
			const auto end = a_s.endings.find(a_s.endingIds.Resolve(a_endBeat));
			if (!a_endBeat.empty() && end != a_s.endings.end() && end->is_object()) {
				for (const auto& [k, v] : end->items()) {
					if (k != "summon" && v.is_object() && e.contains(k) && e[k].is_object()) e[k].update(v);
					else e[k] = v;
				}
				logger::info("quests: start '{}': the story ended on '{}': its ending adds {}", a_s.id, a_endBeat, end->dump());
			}
			logger::info("quests: start '{}' ({} / {}): applying its end {}", a_s.id, a_s.pack, a_s.quest, e.dump());
			StartCooldown(a_s);
			if (e.contains("affection") && e["affection"].is_object()) ApplyAffection(a_s, e["affection"], a_actor);
			if (e.contains("flags") && e["flags"].is_object()) Scripts::ApplySets(e["flags"]);
			if (e.contains("globals") && e["globals"].is_object()) SetGlobals(e["globals"], a_s.id);
			const auto quest = [&](const std::string& a_key) -> RE::TESQuest* {
				const auto it = d->keys.find(a_s.pack + "|" + a_key);
				return it == d->keys.end() ? nullptr : RE::TESForm::LookupByID<RE::TESQuest>(it->second);
			};
			if (e.contains("stage") && e["stage"].is_number_integer()) SetStage(quest(a_s.quest), static_cast<std::uint16_t>(e["stage"].get<int>()), "after start '" + a_s.id + "'");
			if (e.contains("quests") && e["quests"].is_object())
				for (const auto& [k, v] : e["quests"].items()) {
					if (!v.is_number_integer()) continue;
					const auto stage = static_cast<std::uint16_t>(v.get<int>());
					if (k.find('|') == std::string::npos) {
						SetStage(quest(k), stage, "after start '" + a_s.id + "'");
						continue;
					}
					// another mod's quest ("Their.esp|504852")
					const auto other = ResolveId(k);
					if (!RE::TESForm::LookupByID<RE::TESQuest>(other)) {
						logger::warn("quests: start '{}': {} is not a quest in the game (is that mod enabled?): its stage is not set", a_s.id, k);
						continue;
					}
					if (const auto generation = g_events.Capture())
						SetTheirStageSoon(other, stage, a_actor ? a_actor->GetHandle() : RE::ActorHandle(),
							"after start '" + a_s.id + "' (" + k + ")", *generation);
				}
			if (e.value("complete", false))
				if (const auto q = quest(a_s.quest); q && !CallQuest(q, "CompleteQuest")) logger::warn("quests: Quest.CompleteQuest could not be called");
			if (e.contains("transform") && e["transform"].is_object()) {
				const auto& t = e["transform"];
				const auto who = ActorOf(a_s.pack, t.value("npc", std::string()));
				if (!who) logger::info("quests: start '{}': {} is not near: no transform", a_s.id, t.value("npc", std::string()));
				// the story's scene is still ending: the turn waits until the actor is out of it
				else Transform::TurnSoon(who->GetHandle(), t.value("into", std::string()), t.value("back", false), t.contains("requires") ? t["requires"] : json::object());
			}
			if (e.contains("turnBack"))
				for (const auto& k : e["turnBack"].is_array() ? e["turnBack"] : json::array({ e["turnBack"] }))
					if (k.is_string()) Transform::TurnBack(ActorOf(a_s.pack, k.get<std::string>()), "a Turn back effect");
			if (e.contains("summon"))
				Summon::Spawn(e["summon"], a_s.pack, a_s.id, [](Summon::Refs refs, std::string) { Summon::Park(refs); });
			return a_endBeat.empty() ? json::object() : RunResult::Flags(e);
		}
	}

	namespace
	{
		// a quest's powers (its spell starts): the player has them while it runs, not before and not after
		void SyncPowers(const QuestDef& a_def)
		{
			if (a_def.powers.empty()) return;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto q = RE::TESForm::LookupByID<RE::TESQuest>(a_def.form);
			if (!pc || !q) return;
			const bool want = Running(q) && !q->IsCompleted();
			for (const auto id : a_def.powers) {
				const auto sp = RE::TESForm::LookupByID<RE::SpellItem>(id);
				if (!sp) continue;
				if (want && !pc->HasSpell(sp)) {
					pc->AddSpell(sp);
					logger::info("quests: the player gets the power '{}' (quest '{}')", sp->GetFullName(), a_def.key);
				} else if (!want && pc->HasSpell(sp)) {
					pc->RemoveSpell(sp);
					logger::info("quests: the power '{}' is taken away (quest '{}' is over)", sp->GetFullName(), a_def.key);
				}
			}
		}
	}

	namespace detail
	{
		// each quest with Interact starts has a perk; the player needs it for the prompts to show. AddPerk keeps it in
		// the save; a quest's perk is given again on every load, so a new game and an old save both get it.
		void GrantPerks()
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return;
			const auto d = Snapshot();
			for (const auto& [_, q] : d->quests) {
				if (!q.perk) continue;
				const auto perk = RE::TESForm::LookupByID<RE::BGSPerk>(q.perk);
				if (!perk) continue;
				if (pc->HasPerk(perk)) continue;
				pc->AddPerk(perk);
				logger::info("quests: pack {}: the player gets the perk of quest '{}' (its prompts)", q.pack, q.key);
			}
		}

		// the objectives, the powers and the "starts after" checks of one quest (kResyncAll: every pack quest); idempotent
		void Resync(RE::FormID a_quest)
		{
			const auto d = Snapshot();
			if (a_quest == kResyncAll) {
				for (const auto& [_, q] : d->quests) {
					Sync(q);
					CheckAfter(q);
				}
				return;
			}
			if (const auto it = d->quests.find(a_quest); it != d->quests.end()) Sync(it->second);
			// another mod's quest moved on: the quests that start after it
			if (const auto w = d->watch.find(a_quest); w != d->watch.end())
				for (const auto f : w->second)
					if (const auto it = d->quests.find(f); it != d->quests.end()) CheckAfter(it->second);
		}

		// a stage event comes before the stage is applied, and a Papyrus SetStage (a story end, a flag) may finish
		// later: look again after kResyncDelays so the journal and the quests that start on that stage follow live,
		// not only after a load. One burst per quest at a time.
		void QueueLookAgain(RE::FormID a_quest)
		{
			const auto generation = g_events.Capture();
			if (!generation || !g_resync.Reserve(a_quest)) return;
			std::thread([a_quest, generation = *generation]() {
				for (std::size_t i = 0; i < kResyncDelays.size(); ++i) {
					std::this_thread::sleep_for(i == 0 ? kResyncDelays[0] : kResyncDelays[i] - kResyncDelays[i - 1]);
					const bool last = i + 1 == kResyncDelays.size();
					const auto tasks = SKSE::GetTaskInterface();
					if (!tasks) { g_resync.Release(a_quest); return; }
					tasks->AddTask([a_quest, generation, last]() {
						if (last) g_resync.Release(a_quest);
						if (g_events.Accept(generation)) Resync(a_quest);
					});
				}
			}).detach();
		}
	}

	namespace
	{
		using Say = std::function<void(const std::string&)>;

		// the comparisons of a gate (one, or a list) -> the smallest whole number >= 0 that passes all, or nullopt
		std::optional<std::int32_t> LowestPassing(const json& a_conds)
		{
			std::vector<json> list;
			if (a_conds.is_array())
				for (const auto& c : a_conds) list.push_back(c);
			else list.push_back(a_conds);
			std::set<std::int32_t> cand{ 0 };
			for (const auto& c : list) {
				std::string t = c.is_string() ? c.get<std::string>() : c.is_number() ? std::to_string(c.get<std::int64_t>()) : std::string();
				std::erase_if(t, [](unsigned char x) { return !(std::isdigit(x) || x == '-' || x == '.'); });
				try {
					const auto n = static_cast<std::int32_t>(std::stod(t));
					cand.insert(n);
					cand.insert(n + 1);
				} catch (...) {
					return std::nullopt;
				}
			}
			for (const auto n : cand)
				if (n >= 0 && std::ranges::all_of(list, [n](const json& c) { return Compare(n, c); })) return n;
			return std::nullopt;
		}
		// merge { key: comparison or [comparisons] } objects into key -> [comparisons]
		void MergeCmp(std::map<std::string, json>& a_out, const json& a_obj)
		{
			if (!a_obj.is_object()) return;
			for (const auto& [k, v] : a_obj.items()) {
				auto& list = a_out[k];
				if (!list.is_array()) list = json::array();
				if (v.is_array())
					for (const auto& x : v) list.push_back(x);
				else list.push_back(v);
			}
		}
		bool InHours(float a_h, const json& a_r)
		{
			const auto from = a_r[0].get<float>(), to = a_r[1].get<float>();
			return from <= to ? a_h >= from && a_h < to : a_h >= from || a_h < to;
		}

		// "<plugin>|<6 hex>": a placed reference, or a base NPC's reference (loaded or not: unique NPCs are persistent)
		RE::Actor* FindActor(const std::string& a_id)
		{
			const auto form = RE::TESForm::LookupByID(ResolveId(a_id));
			if (!form) return nullptr;
			if (const auto a = form->As<RE::Actor>()) return a;
			const auto npc = form->As<RE::TESNPC>();
			if (!npc) return nullptr;
			RE::Actor* dead = nullptr;
			const auto& [map, lock] = RE::TESForm::GetAllForms();
			const RE::BSReadLockGuard l{ lock };
			if (map)
				for (const auto& [_, f] : *map) {
					const auto a = f ? f->As<RE::Actor>() : nullptr;
					if (!a || a->GetActorBase() != npc || a->IsDeleted()) continue;
					if (!a->IsDead()) return a;
					dead = a;
				}
			return dead;
		}

		struct SetupRun
		{
			std::string                  story, what;   // what: "through quest start <quest>/<id>" or "with OStimVN.StartScriptWith"
			std::optional<StartDef>      start;
			RE::ActorHandle              lead;
			std::vector<RE::ActorHandle> cast;          // without the lead
			json                         where;
			std::uint64_t                generation = 0;
			Say                          say;
		};

		void SetupStart(std::shared_ptr<SetupRun> a_run)
		{
			const auto lead = a_run->lead.get().get();
			if (!lead) return a_run->say("setup " + a_run->story + ": " + "the lead actor is gone");
			if (!a_run->where.is_null() && !Scripts::PlayerWherePasses(a_run->where))
				a_run->say("setup " + a_run->story + ": warning: the player is not where the story wants (" + a_run->where.dump() + "); it may refuse");
			a_run->say("setup " + a_run->story + ": starting " + a_run->what + " (the result: OStimVN.log)");
			if (a_run->start) {
				OnStart(*a_run->start, lead, a_run->generation);
				return;
			}
			RE::Actor* none = nullptr;
			const bool ok = CallStatic("OStimVN", "StartScriptWith", [say = a_run->say, story = a_run->story](const Var& r) {
				say("setup " + story + ": StartScriptWith = " + std::to_string(r.IsInt() ? r.GetSInt() : -1));
			},
				RE::BSFixedString(a_run->story), lead, none, none, none);
			if (!ok) a_run->say("setup " + a_run->story + ": OStimVN.StartScriptWith could not be called (is OStimVN.pex installed?)");
		}

		// after the move: the player's cell loaded, then the cast to the player, then their 3D (up to 15 s), then the start
		void SetupArrive(std::shared_ptr<SetupRun> a_run, int a_try, bool a_castMoved)
		{
			if (!g_events.Accept(a_run->generation)) return;
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto ui = RE::UI::GetSingleton();
			const bool loading = !player || !player->Is3DLoaded() || (ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME));
			std::vector<RE::Actor*> all;
			if (const auto l = a_run->lead.get().get()) all.push_back(l);
			for (const auto& h : a_run->cast)
				if (const auto a = h.get().get()) all.push_back(a);
			if (!loading && !a_castMoved) {
				for (const auto a : all)
					if (a->GetParentCell() != player->GetParentCell() || a->GetPosition().GetDistance(player->GetPosition()) > 600.0f) {
						a->MoveTo(player);
						a_run->say("setup " + a_run->story + ": " + std::string(a->GetDisplayFullName()) + " -> the player");
					}
				a_castMoved = true;
			}
			const bool ready = !loading && a_castMoved && std::ranges::all_of(all, [](RE::Actor* a) { return a->Is3DLoaded(); });
			if (ready) return SetupStart(a_run);
			if (a_try >= 60) return a_run->say("setup " + a_run->story + ": refused: the player or the cast did not load within 15 s");
			std::thread([a_run, a_try, a_castMoved]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(250));
				SKSE::GetTaskInterface()->AddTask([a_run, a_try, a_castMoved]() { SetupArrive(a_run, a_try + 1, a_castMoved); });
			}).detach();
		}
	}

	void Setup(const std::string& a_story, std::function<void(const std::string&)> a_say)
	{
		const auto id = Scripts::CanonicalId(a_story);
		const auto say = [&](const std::string& m) { a_say("setup " + id + ": " + m); };
		std::vector<std::string> why;   // every reason it can't, all said at once
		const auto story = Scripts::Get(id);
		if (!story.is_object()) return say("refused: no story '" + a_story + "' is loaded");
		const auto mainId = story.contains("versionOf") && story["versionOf"].is_string() ? story["versionOf"].get<std::string>() : id;
		const auto main = Scripts::Get(mainId);
		const auto field = [&](const char* k) { return story.contains(k) ? story[k] : main.is_object() && main.contains(k) ? main[k] : json(); };
		const auto rq = field("requires").is_object() ? field("requires") : json::object();
		const auto cast = field("cast").is_object() ? field("cast") : json::object();
		const auto generation = g_events.Capture();
		if (!generation) return say("refused: a game is loading");

		// the quest start that plays it (its when is the rest of the gate)
		const auto d = Snapshot();
		std::optional<StartDef> start;
		for (const auto& [_, st] : d->starts)
			if (!start && std::ranges::any_of(st.stories, [&](const std::string& x) { return x == id || x == mainId; })) start = st;
		const auto when = start ? start->when : json::object();
		const QuestDef* quest = nullptr;
		if (start)
			if (const auto k = d->keys.find(start->pack + "|" + start->quest); k != d->keys.end())
				if (const auto q = d->quests.find(k->second); q != d->quests.end()) quest = &q->second;

		// the hour: inside every range
		std::vector<json> ranges;
		for (const auto& r : { rq.value("hour", json()), when.value("hour", json()) })
			if (r.is_array() && r.size() == 2 && r[0].is_number() && r[1].is_number()) ranges.push_back(r);
		std::optional<float> hour;
		for (const auto& r : ranges) {
			const auto h = std::fmod(r[0].get<float>() + 0.5f, 24.0f);
			if (!hour && std::ranges::all_of(ranges, [h](const json& x) { return InHours(h, x); })) hour = h;
		}
		if (!ranges.empty() && !hour) why.push_back("the story's and the start's hours don't overlap");

		// other quests' stages (raised only), the own quest's stage, flags, globals
		std::vector<std::pair<RE::TESQuest*, std::uint16_t>> stages;
		std::map<std::string, json> quests;
		MergeCmp(quests, rq.value("quest", json()));
		MergeCmp(quests, when.value("quests", json()));
		for (const auto& [qid, conds] : quests) {
			const auto q = RE::TESForm::LookupByID<RE::TESQuest>(ResolveId(qid));
			if (!q) { why.push_back("the quest " + qid + " is not in the game (is its plugin enabled?)"); continue; }
			const auto cur = static_cast<std::int32_t>(q->GetCurrentStageID());
			if (std::ranges::all_of(conds, [cur](const json& c) { return Compare(cur, c); })) continue;
			const auto n = LowestPassing(conds);
			if (!n) why.push_back("no stage of " + qid + " passes " + conds.dump());
			else if (*n < cur) why.push_back(fmt::format("{} is at stage {}, the gate wants {}: a stage never goes back (use an earlier save)", qid, cur, conds.dump()));
			else stages.emplace_back(q, static_cast<std::uint16_t>(*n));
		}
		if (quest && when.contains("stage")) {
			const auto q = RE::TESForm::LookupByID<RE::TESQuest>(quest->form);
			const auto cur = q ? static_cast<std::int32_t>(q->GetCurrentStageID()) : 0;
			const auto n = LowestPassing(when["stage"]);
			if (!q) why.push_back("the quest '" + start->quest + "' is not in the game (export and enable its plugin)");
			else if (!Compare(cur, when["stage"]) && (!n || *n < cur)) why.push_back(fmt::format("the quest '{}' is at stage {}, the start wants {} (a stage never goes back: use an earlier save)", start->quest, cur, when["stage"].dump()));
			else if (!Compare(cur, when["stage"])) stages.emplace_back(q, static_cast<std::uint16_t>(*n));
		}
		std::map<std::string, json> flags;
		MergeCmp(flags, rq.value("flags", json()));
		MergeCmp(flags, when.value("flags", json()));
		std::vector<std::pair<std::string, std::int32_t>> setFlags;
		for (const auto& [k, conds] : flags) {
			const auto cur = Scripts::GetFlag(k);
			if (std::ranges::all_of(conds, [cur](const json& c) { return Compare(cur, c); })) continue;
			if (const auto n = LowestPassing(conds)) setFlags.emplace_back(k, *n);
			else why.push_back("no value of the flag " + k + " passes " + conds.dump());
		}
		std::map<std::string, json> globals;
		MergeCmp(globals, rq.value("global", json()));
		MergeCmp(globals, when.value("globals", json()));
		std::vector<std::pair<RE::TESGlobal*, float>> setGlobals;
		for (const auto& [gid, conds] : globals) {
			const auto g = RE::TESForm::LookupByID<RE::TESGlobal>(ResolveId(gid));
			if (!g) { why.push_back("the global " + gid + " is not in the game"); continue; }
			if (std::ranges::all_of(conds, [g](const json& c) { return Compare(static_cast<std::int32_t>(g->value), c); })) continue;
			if (const auto n = LowestPassing(conds)) setGlobals.emplace_back(g, static_cast<float>(*n));
			else why.push_back("no value of the global " + gid + " passes " + conds.dump());
		}

		// the people: the start's actor leads, then the story's cast
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player) return say("refused: no player");
		std::vector<std::pair<std::string, std::string>> people;   // (who, id)
		if (start && !start->npc.empty()) {
			if (const auto n = d->npcs.Find(start->pack + ":" + start->npc)) people.emplace_back(start->npc, n->ref.empty() ? n->id : n->ref);
			else why.push_back("the start's actor '" + start->npc + "' is not in quests.json");
		}
		for (const auto& [role, c] : cast.items()) {
			const auto cid = c.is_object() ? StrOf(c, "id") : std::string();
			if (cid.empty()) continue;
			const auto base = RE::TESForm::LookupByID(ResolveId(cid));
			bool same = false;
			for (const auto& [_, pid] : people) {
				const auto a = FindActor(pid);
				same = same || (a && base && (a == base || a->GetActorBase() == base));
			}
			if (!same) people.emplace_back(role, cid);
		}
		if (people.empty()) why.push_back("no one to bring: the story's cast names no character and no quest start plays it (start it by hand: OSVCall start)");
		std::vector<RE::Actor*> actors;
		for (const auto& [who, pid] : people) {
			const auto a = FindActor(pid);
			if (!a) why.push_back(who + " (" + pid + ") is not in the game");
			else if (a->IsDead()) why.push_back(who + " (" + pid + ") is dead");
			else if (a->IsDisabled()) why.push_back(who + " (" + pid + ") is disabled in this save");
			else actors.push_back(a);
		}
		// the player's sex the start's pairing leaves (two letters: the actor's and the player's)
		const auto pairing = StrOf(when, "pairing");
		if (pairing.size() == 2 && !actors.empty() && start && !start->npc.empty()) {
			const auto female = [](RE::Actor* a) { const auto b = a->GetActorBase(); return b && b->GetSex() == RE::SEX::kFemale; };
			auto rest = pairing;
			if (const auto at = rest.find(female(actors[0]) ? 'F' : 'M'); at != std::string::npos) rest.erase(at, 1);
			if (rest.size() == 1 && rest[0] != (female(player) ? 'F' : 'M'))
				why.push_back(std::string("the start is for a ") + (rest[0] == 'F' ? "female" : "male") + " player (pairing " + pairing + "): load such a save");
		}

		// the place: the player there already, or with the lead when the lead is there, or the location's interior cell
		const auto where = rq.contains("where") && rq["where"].is_object() ? rq["where"] : when.contains("where") && when["where"].is_object() ? when["where"] : json();
		RE::TESObjectCELL* coc = nullptr;
		bool toLead = false;
		std::vector<std::string> places;
		if (where.is_object() && where.contains("places") && where["places"].is_array())
			for (const auto& p : where["places"])
				if (p.is_string()) places.push_back(p.get<std::string>());
		const auto at = [&](const RE::BGSLocation* a_loc) { return std::ranges::any_of(places, [a_loc](const std::string& p) { return Scripts::LocationIs(a_loc, p); }); };
		if (!actors.empty()) {
			if (places.empty()) toLead = true;
			else if (at(player->GetCurrentLocation())) toLead = false;
			else if (at(actors[0]->GetCurrentLocation())) toLead = true;
			else if (const auto dh = RE::TESDataHandler::GetSingleton()) {
				for (const auto& p : places) {
					const auto loc = RE::TESForm::LookupByID<RE::BGSLocation>(ResolveId(p));
					if (!loc) continue;
					for (const auto cell : dh->interiorCells)
						if (!coc && cell && cell->GetLocation() == loc) coc = cell;
				}
				if (!coc) why.push_back("can't reach the place " + where["places"].dump() + ": " + std::string(actors[0]->GetDisplayFullName()) +
										" is elsewhere and no interior cell has that location (a kind of place like \"inn\" is not picked for you: coc to one, then OSVCall setup again)");
			}
		}

		if (!why.empty()) {
			say("refused:");
			for (const auto& w : why) a_say("  - " + w);
			return;
		}

		// apply: the hour, stages, flags, globals, then the move
		if (hour)
			if (const auto cal = RE::Calendar::GetSingleton(); cal && cal->gameHour) {
				cal->gameHour->value = *hour;
				say(fmt::format("hour {:.1f}", *hour));
			}
		for (const auto& [q, n] : stages) {
			SetStage(q, n, "OSVCall setup " + id);
			say(fmt::format("setstage {} {}", q->GetFormEditorID(), n));
		}
		for (const auto& [k, n] : setFlags) {
			Scripts::SetFlag(k, n);
			say(fmt::format("flag {} = {}", k, n));
		}
		for (const auto& [g, v] : setGlobals) {
			g->value = v;
			say(fmt::format("global {} = {}", g->GetFormEditorID(), v));
		}
		if (!setFlags.empty()) RefreshGates();
		auto run = std::make_shared<SetupRun>();
		run->story = id;
		run->start = start;
		run->what = start ? "through the quest start " + start->quest + "/" + start->id : std::string("with OStimVN.StartScriptWith");
		run->lead = actors[0]->GetHandle();
		for (std::size_t i = 1; i < actors.size(); ++i) run->cast.push_back(actors[i]->GetHandle());
		run->where = where;
		run->generation = *generation;
		run->say = a_say;
		if (coc) {
			say(std::string("coc ") + coc->GetFormEditorID());
			player->CenterOnCell(coc);
		} else if (toLead && (actors[0]->GetParentCell() != player->GetParentCell() || actors[0]->GetPosition().GetDistance(player->GetPosition()) > 1500.0f)) {
			say("player -> " + std::string(actors[0]->GetDisplayFullName()));
			player->MoveTo(actors[0]);
		}
		SetupArrive(run, 0, false);
	}

	void FlagsChanged()
	{
		if (g_gatesQueued.exchange(true)) return;
		if (const auto t = SKSE::GetTaskInterface()) t->AddTask([]() { RefreshGates(); QueueLookAgain(kResyncAll); });
		else g_gatesQueued = false;
	}
}
