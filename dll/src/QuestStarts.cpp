// Quests (QuestsInternal.h has the whole picture): what starts a story. The player's dialogue line, prompt or spell,
// the story menu, the Follow me / Here / Start the scene here choices, event starts (arriving, waking up, the hour,
// a script's event), refusals, and the run from the decided start to OStim's thread and the story's end.
#include "DestinationRoute.h"
#include "QuestsInternal.h"
#include "Scenes.h"

namespace OSV::Quests
{
	namespace
	{
		// the start whose story plays now (one player scene at a time); its onEnd waits for OSV_ScriptEnd
		// One start transaction: the run id and the load generation go from the decided start (Play) to OStim's thread
		// (BindRun) or the failure (FailRun, a load, or the expiry of a start OStim never bound).
		struct Pending
		{
			QuestLaunch     launch;
			RE::FormID      info = 0;
			RE::ActorHandle actor;   // the start's actor (a turn back after the story)
			std::string     playing;
			std::uint64_t   generation = 0;               // g_events' load generation of the decided start
			std::vector<RE::ActorHandle> held;           // the cast held in place (start "holdCast") until bind or failure
			std::chrono::steady_clock::time_point since;  // decided at
			std::chrono::steady_clock::time_point busy;   // last seen with the dialogue open or a player scene running
			Summon::Refs summons;
		};
		std::optional<Pending> g_pending;
		struct EventLaunch
		{
			RE::FormID start = 0;   // the start whose stories are being checked
		};
		std::weak_ptr<EventLaunch> g_eventLaunch;   // held through the asynchronous story checks and StartScript
		std::weak_ptr<EventLaunch> g_summonLaunch;
		DestinationBackoff g_destinationBackoff;   // destinations that failed this load (DestinationRoute.h)
		std::uint64_t      g_destinationGeneration = 0;
		struct StoryOption
		{
			std::string story, version;
			bool solo;
			std::optional<std::vector<RE::ActorHandle>> cast;   // exact cast checked for a summon
		};
		// the story menu on screen: its token and what it offers
		struct Menu
		{
			std::uint64_t            token = 0;
			std::string              start;   // "<pack>|<quest>|<id>"
			RE::FormID               info = 0;
			RE::ActorHandle          actor;
			std::vector<StoryOption> stories;
			std::uint64_t            generation = 0;
			Summon::Refs             summons;
		};
		std::optional<Menu> g_menu;
		std::uint64_t       g_menuToken = 0;
		std::deque<std::string> g_refusalMessages;
		bool g_refusalPollQueued = false;

		struct RefusalSubtitle
		{
			RE::ObjectRefHandle speaker;
			std::string text;
		};
		std::shared_ptr<const RefusalSubtitle> g_refusalSubtitle;

		// Matches the records in data/OStimVN.esp (tools/build-follow-plugin.js).
		constexpr RE::FormID kFollowQuest = 0x801, kFollowMessage = 0x80B;
		constexpr std::array<RE::FormID, 3> kFollowInfos{ 0x803, 0x806, 0x809 };
		struct Meeting
		{
			std::uint64_t token, generation;
			RE::FormID info;
			std::string story;
			RE::ActorHandle speaker;
			std::vector<RE::ActorHandle> actors;   // exact non-player cast, empty for solo
		};
		struct Escort
		{
			Meeting meeting;
			Follow::Progress progress;
			std::optional<float> restStarted;
			bool placeRequested = false;
			bool checking = false;
		};
		std::optional<Meeting> g_where;
		bool g_whereShowing = false;
		std::optional<Escort> g_escort;
		std::uint64_t g_meetingToken = 0;

		// The native NPC activation can only be resumed after the message box closes.
		struct FollowReply
		{
			std::uint64_t token, generation;
			RE::ActorHandle speaker;
			RE::FormID npc, object;
			std::uint8_t activation;
			std::int32_t count;
			Follow::Action action = Follow::Action::further;
		};
		std::optional<FollowReply> g_followReply;
	}

	namespace detail
	{
		// Papyrus Debug.Notification (the corner message)
		void Notify(const std::string& a_msg)
		{
			if (!CallStatic("Debug", "Notification", nullptr, RE::BSFixedString(a_msg))) logger::warn("quests: Debug.Notification could not be called");
		}
	}

	namespace
	{
		bool CanOpenGameplayMessage()
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto ui = RE::UI::GetSingleton();
			if (!pc || !pc->Get3D() || !ui || g_pending || g_menu || Scene::PlayerThreadRunning() ||
				ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
				RE::MessageBoxMenu::GetQueueSize() != 0) return false;
			return std::ranges::none_of(ui->menuStack, [](const auto& menu) {
				return menu && (menu->PausesGame() || menu->UsesCursor() || menu->UsesMenuContext() || menu->Modal());
			});
		}

		void PollRefusalMessages(std::uint64_t a_generation)
		{
			const auto tasks = SKSE::GetTaskInterface();
			if (!tasks || g_refusalPollQueued || g_refusalMessages.empty()) return;
			g_refusalPollQueued = true;
			auto poll = g_events.Guard(a_generation, [a_generation]() {
				g_refusalPollQueued = false;
				if (!g_refusalMessages.empty() && CanOpenGameplayMessage()) {
					auto text = std::move(g_refusalMessages.front());
					g_refusalMessages.pop_front();
					// Queue the native equivalent of Debug.MessageBox on this game-thread task.
					// A Papyrus dispatch could run after the player opens another menu.
					RE::DebugMessageBox(text.c_str());
				}
				PollRefusalMessages(a_generation);
			});
			std::thread([tasks, poll = std::move(poll)]() mutable {
				std::this_thread::sleep_for(std::chrono::milliseconds(200));
				tasks->AddTask(std::move(poll));
			}).detach();
		}

		void QueueRefusalMessage(std::string a_text, std::uint64_t a_generation)
		{
			g_refusalMessages.push_back(std::move(a_text));
			PollRefusalMessages(a_generation);
		}

		void ClearRefusalSubtitle()
		{
			const auto caption = std::exchange(g_refusalSubtitle, nullptr);
			if (!caption) return;
			const auto actor = caption->speaker.get();
			const auto subtitles = RE::SubtitleManager::GetSingleton();
			if (!actor || !subtitles) return;
			// The actor may have begun another line before ours expired.
			bool isCurrent = false;
			{
				const RE::BSSpinLockGuard lock(subtitles->lock);
				for (const auto& line : subtitles->subtitles) {
					if (line.speaker != caption->speaker) continue;
					if (line.subtitle.c_str() != caption->text) return;
					isCurrent = true;
				}
			}
			if (isCurrent) subtitles->RemoveSubtitle(actor.get());
		}

		// a_version: the version whose check gave a_reason; for "sexes" / "requirements" its detail (which slot no actor can
		// take) goes to the log and the console, and the default notice names that slot
		void RefuseStart(const StartDef& a_start, RE::Actor* a_actor, const std::string& a_name,
			const std::string& a_reason, std::uint64_t a_generation, const std::string& a_version = {})
		{
			// an event start (on) refuses quietly: its detail goes to the log only
			const auto brief = a_version.empty() ? std::string() : Scripts::ReportRefusal(a_version, a_reason, a_start.on.empty());
			if (!a_start.on.empty()) return;
			const std::string text = a_start.refuse.empty() ? "Not now." : a_start.refuse;
			if (!a_start.dialogueRefusals) {
				if (a_start.refuse.empty() && !brief.empty()) {
					Notify(a_name + ": Not now: " + brief + " (details: console ~)");
					return;
				}
				const auto reason = a_start.refuse.empty() && !a_reason.empty() && a_reason != "busy" ? " (" + a_reason + ")" : "";
				Notify(a_name + ": " + text + reason);
				return;
			}
			const auto subtitles = RE::SubtitleManager::GetSingleton();
			if (a_start.interact || !a_actor || a_actor->IsPlayerRef() || a_actor->IsDead() ||
				!a_actor->Is3DLoaded() || !subtitles) {
				QueueRefusalMessage(text, a_generation);
				return;
			}
			ClearRefusalSubtitle();
			const auto caption = std::make_shared<RefusalSubtitle>(RefusalSubtitle{
				a_actor->RE::TESObjectREFR::GetHandle(), text
			});
			g_refusalSubtitle = caption;
			subtitles->AddSubtitle(a_actor, caption->text.c_str(), true);
			const auto duration = std::chrono::milliseconds(std::clamp<std::size_t>(text.size() * 45, 4500, 12000));
			auto clear = g_events.Guard(a_generation, [caption]() {
				if (g_refusalSubtitle == caption) ClearRefusalSubtitle();
			});
			std::thread([duration, clear = std::move(clear)]() mutable {
				std::this_thread::sleep_for(duration);
				if (const auto tasks = SKSE::GetTaskInterface()) tasks->AddTask(std::move(clear));
			}).detach();
		}

		// a story for the player alone (one slot in its pairing): it plays without the actor (a fallback such as "the
		// atronach stays in the lines")
		bool Solo(const std::string& a_story, bool a_exact = false)
		{
			if (Scripts::IsWatch(a_story)) return false;
			const auto sc = Scripts::Get(a_exact ? a_story : Scripts::Story(a_story));
			if (!sc.is_object() || !sc.contains("pairing")) return false;
			const auto& p = sc["pairing"];
			return (p.is_string() && p.get<std::string>().size() == 1) || (p.is_array() && p.size() == 1);
		}

		std::vector<RE::Actor*> CastWith(const std::string& a_story, RE::Actor* a_actor)
		{
			if (!a_actor) return {};
			return ResolveQuestCast(Scripts::Get(a_story), a_actor, Characters::IdOf(a_actor),
				[](const std::string& a_id, float a_radius) -> RE::Actor* {
					const auto found = Scripts::NearbyCharacters({ a_id }, a_radius);
					return found.empty() ? nullptr : found.front();
				});
		}

		std::vector<RE::Actor*> CastWithSummons(const StartDef& a_start, const std::string& a_story,
			RE::Actor* a_speaker, const Summon::Refs& a_refs)
		{
			const auto sc = Scripts::Get(a_story);
			std::vector<RE::Actor*> pool, actors;
			const auto add = [](auto& to, RE::Actor* a) {
				if (a && !a->IsPlayerRef() && std::ranges::find(to, a) == to.end()) to.push_back(a);
			};
			for (const auto id : a_refs) add(pool, RE::TESForm::LookupByID<RE::Actor>(id));
			add(pool, a_speaker);
			auto slots = Scenes::SlotTypes(Scripts::StartScene(a_story)).value_or(std::vector<std::string>{});
			const auto pairing = sc.is_object() ? sc.value("pairing", json()) : json();
			const auto count = pairing.is_string() ? pairing.get_ref<const std::string&>().size() :
				pairing.is_array() ? pairing.size() : slots.size();
			const auto playerSlots = Scripts::IsWatch(a_story) ? 0u : 1u;
			if (count == 1 && playerSlots == 1) return {};
			const auto consumeType = [&](RE::Actor* actor) {
				const auto found = std::ranges::find(slots, Scenes::ActorType(actor));
				if (found != slots.end()) slots.erase(found);
			};
			if (playerSlots) consumeType(RE::PlayerCharacter::GetSingleton());
			const auto cast = sc.is_object() ? sc.value("cast", json()) : json();
			const auto requirements = sc.is_object() ? sc.value("requires", json()) : json();
			const auto nearby = requirements.is_object() ? requirements.value("nearby", json()) : json();
			const auto roles = Scripts::CastOrder(a_story);
			// Named roles bind by base first. An unnamed role can claim the summon with its key.
			for (const auto& role : roles) {
				const auto id = StrOf(cast[role], "id");
				if (role == "player" || id == "player" || id.empty()) continue;
				const auto distance = nearby.is_object() && nearby.contains(role) && nearby[role].is_number() ? nearby[role].get<float>() : 2000.0f;
				auto* actor = Summon::Named(a_start.pack, role, a_refs);
				if (actor && FoldId(Characters::IdOf(actor)) != FoldId(id)) actor = nullptr;
				if (!actor) {
					const auto found = std::ranges::find_if(pool, [&](RE::Actor* a) {
						return std::ranges::find(actors, a) == actors.end() && FoldId(Characters::IdOf(a)) == FoldId(id);
					});
					if (found != pool.end()) actor = *found;
				}
				if (!actor && cast[role].value("optional", false) != true) {
					const auto found = Scripts::NearbyCharacters({ id }, distance);
					if (!found.empty()) actor = found.front();
				}
				const auto before = actors.size();
				add(actors, actor);
				if (actors.size() != before) consumeType(actor);
			}
			const auto wanted = count > playerSlots ? count - playerSlots : pool.size();
			std::set<RE::Actor*> reserved;
			for (const auto& role : roles)
				if (role != "player" && StrOf(cast[role], "id").empty())
					if (const auto a = Summon::Named(a_start.pack, role, a_refs)) reserved.insert(a);
			const auto fill = [&]() {
				auto available = [&](RE::Actor* a) { return !reserved.contains(a) && std::ranges::find(actors, a) == actors.end(); };
				auto it = std::ranges::find_if(pool, [&](RE::Actor* a) {
					return available(a) && std::ranges::find(slots, Scenes::ActorType(a)) != slots.end();
				});
				if (it == pool.end()) it = std::ranges::find_if(pool, available);
				if (it == pool.end()) return false;
				add(actors, *it);
				consumeType(*it);
				return true;
			};
			for (const auto& role : roles) {
				if (role == "player" || !StrOf(cast[role], "id").empty()) continue;
				if (const auto a = Summon::Named(a_start.pack, role, a_refs)) {
					if (std::ranges::find(actors, a) == actors.end()) {
						add(actors, a);
						consumeType(a);
					}
				} else if (actors.size() < wanted) fill();
			}
			while (actors.size() < wanted && fill()) {}
			return actors;
		}

		// A start with "holdCast": its NPCs don't walk off (a vanilla package, a schedule) between the decided start and
		// OStim taking them, which can be seconds (the start guard, OStim's dialogue wait and fade). Papyrus
		// Actor.SetDontMove, as OStim does itself when it takes an actor.
		std::vector<RE::ActorHandle> HoldCast(const std::string& a_run, const std::vector<RE::Actor*>& a_actors)
		{
			std::vector<RE::ActorHandle> held;
			for (const auto a : a_actors) {
				if (!a || a->IsPlayerRef() || Scene::InAnyThread(a)) continue;
				if (!CallMethod(a, "SetDontMove", nullptr, true)) {
					logger::warn("quests: run {}: Actor.SetDontMove could not be called for {:08X}", a_run, a->GetFormID());
					continue;
				}
				held.push_back(a->GetHandle());
				logger::info("quests: run {}: holding {} ({:08X}) in place until the scene starts", a_run, a->GetDisplayFullName(), a->GetFormID());
			}
			return held;
		}

		// The hold ends on bind, failure, cancel or expiry. An actor in an OStim thread is OStim's now: OStim frees them
		// (DontMove off) at that scene's end, so only the others are let go here.
		void ReleaseHold(Pending& a_p, const char* a_why)
		{
			for (const auto& h : std::exchange(a_p.held, {})) {
				const auto a = h.get();
				if (!a || Scene::InAnyThread(a.get())) continue;
				CallMethod(a.get(), "SetDontMove", nullptr, false);
				logger::info("quests: run {}: {} ({:08X}) may move again ({})", a_p.launch.run, a->GetDisplayFullName(), a->GetFormID(), a_why);
			}
		}

		void WatchUnbound(const std::string& a_run, std::uint64_t a_generation);   // below

		// The story's destination controller (docs/api.md, "Destinations"): the script on the reference in the flag
		// osv.destination.<story> that extends OStimVN_Destination. Not a Papyrus cast: the VM matches a bound script
		// by its exact name, so `Game.GetForm(id) as OStimVN_Destination` is None on a ref whose script is a subclass
		// (GO_QuietHour). Null with the reason when there is none.
		RE::BSTSmartPointer<RE::BSScript::Object> DestinationController(std::int32_t a_flag, std::string& a_why)
		{
			const auto id = FormIdOfFlag(a_flag);
			const auto form = RE::TESForm::LookupByID(id);
			const auto ref = form ? form->As<RE::TESObjectREFR>() : nullptr;
			if (!ref) {
				a_why = form ? "the form is not a placed reference" : "no such form (is its plugin loaded? the mod sets the flag again after each load)";
				return {};
			}
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy) {
				a_why = "the script VM is not ready";
				return {};
			}
			const auto handle = policy->GetHandleForObject(ref->GetFormType(), ref);
			std::string attached;
			{
				RE::BSSpinLockGuard l(vm->attachedScriptsLock);
				const auto it = vm->attachedScripts.find(handle);
				if (it != vm->attachedScripts.end()) {
					const auto& scripts = it->second;
					for (std::uint32_t i = 0; i < scripts.size(); ++i) {
						const auto obj = scripts[i].get();
						auto type = obj ? obj->GetTypeInfo() : nullptr;
						if (!type) continue;
						std::vector<std::string> chain;
						for (; type; type = type->GetParent()) chain.emplace_back(type->GetName());
						if (ExtendsScript(chain, "OStimVN_Destination")) return RE::BSTSmartPointer<RE::BSScript::Object>(obj);
						attached += (attached.empty() ? "" : ", ") + chain.front();
					}
				}
			}
			a_why = "no script on the reference extends OStimVN_Destination (attached: " + (attached.empty() ? std::string("none") : attached) + ")";
			return {};
		}

		// plays one story with the actor (and the rest of its cast near) or alone: OStimVN.StartScript; its end applies
		// the start's end effects
		void Play(const StartDef& a_s, const std::string& a_story, bool a_solo, RE::ActorHandle a_actor,
			std::uint64_t a_generation, std::shared_ptr<EventLaunch> a_launch,
			const std::vector<RE::Actor*>* a_exact = nullptr, Summon::Refs a_refs = {})
		{
			if (!g_events.Accept(a_generation)) return;
			if (g_pending) return Summon::Finish(a_refs, false);
			// a story routed to a destination travels there first (the controller calls OStimVN.StartAtDestination)
			RE::BSTSmartPointer<RE::BSScript::Object> controller;
			if (const auto dest = Scripts::GetFlag("osv.destination." + a_story)) {
				if (g_destinationGeneration != a_generation) {
					g_destinationBackoff.Clear();
					g_destinationGeneration = a_generation;
				}
				if (!g_destinationBackoff.ShouldTry(a_story, dest)) return Summon::Finish(a_refs, false);
				std::string why = "a watch story can't travel";
				if (!Scripts::IsWatch(a_story)) controller = DestinationController(dest, why);
				if (!controller) {
					if (g_destinationBackoff.Failed(a_story, dest))
						logger::warn("quests: '{}': story {} not started: its destination {:08X} can't be used: {}. Not tried again until "
							"osv.destination.{} changes or a save loads", a_s.id, a_story, FormIdOfFlag(dest), why, a_story);
					return Summon::Finish(a_refs, false);
				}
			}
			const auto actor = a_actor.get();
			const auto actors = a_exact ? *a_exact : a_solo ? std::vector<RE::Actor*>{} : CastWith(a_story, actor.get());
			const auto run = Scripts::NewRunId();
			logger::info("quests: '{}' ({} / {}): starting story {}{} (run {}, load {})", a_s.id, a_s.pack, a_s.quest, a_story,
				a_solo ? " (the player alone)" : "", run, a_generation);
			const auto now = std::chrono::steady_clock::now();
			g_pending = Pending{ { run, a_story }, a_s.info, a_actor, {}, a_generation, {}, now, now };
			Summon::Claim(a_refs, actors);
			g_pending->summons = std::move(a_refs);
			if (a_s.holdCast) g_pending->held = HoldCast(run, actors);
			WatchUnbound(run, a_generation);
			const auto then = [run, a_story, a_launch, a_generation](const Var& t) {
				if (!g_pending || g_pending->launch.run != run || g_pending->generation != a_generation) return;
				const auto thread = t.IsInt() ? t.GetSInt() : -1;
				if (thread < 0) {
					logger::warn("quests: story {} did not start (OStimVN.log above says why)", a_story);
					FailRun(run);
				}
			};
			if (controller) logger::info("quests: story {} travels to its destination ({}.TravelAndStart)", a_story, controller->GetTypeInfo()->GetName());
			const bool ok = controller ?
				CallObject(controller, "TravelAndStart", then, RE::BSFixedString(a_story), actors, RE::BSFixedString(run)) :
				CallStatic("OStimVN", "StartAtDestination", then, RE::BSFixedString(a_story), actors, RE::BSFixedString(run));
			if (!ok) {
				logger::error("quests: {} could not be called (is Scripts/OStimVN.pex installed?)", controller ? "TravelAndStart" : "OStimVN.StartAtDestination");
				FailRun(run);
			}
		}

		template <class T>
		T* FollowForm(RE::FormID a_local)
		{
			const auto dh = RE::TESDataHandler::GetSingleton();
			const auto form = dh ? dh->LookupForm(a_local, "OStimVN.esp") : nullptr;
			return form ? form->As<T>() : nullptr;
		}

		const StartDef* MeetingStart(const Data& a_data, const Meeting& a_meeting)
		{
			const auto it = a_data.starts.find(a_meeting.info);
			if (it == a_data.starts.end() || it->second.interact || !it->second.on.empty() ||
				std::ranges::find(it->second.stories, a_meeting.story) == it->second.stories.end()) return nullptr;
			return &it->second;
		}

		// The INFO of a Talk to start. INFOs are not in the form map until the game has loaded them for a conversation,
		// but their topic (owned by the quest) holds them all along. Game thread.
		RE::TESTopicInfo* TopicInfo(RE::FormID a_info, const RE::TESQuest* a_quest)
		{
			if (const auto info = RE::TESForm::LookupByID<RE::TESTopicInfo>(a_info)) return info;
			static std::unordered_map<RE::FormID, RE::TESTopicInfo*> s_found;
			if (const auto it = s_found.find(a_info); it != s_found.end()) return it->second;
			const auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh || !a_quest) return nullptr;
			for (const auto topic : dh->GetFormArray<RE::TESTopic>()) {
				if (!topic || topic->ownerQuest != a_quest || !topic->topicInfos) continue;
				for (std::uint32_t i = 0; i < topic->numTopicInfos; ++i)
					if (const auto info = topic->topicInfos[i]; info && info->GetFormID() == a_info) return s_found[a_info] = info;
			}
			return s_found[a_info] = nullptr;   // not in this quest's topics: not looked for again
		}

		bool TopicAllows(const Data& a_data, const StartDef& a_start, RE::Actor* a_speaker)
		{
			const auto it = a_data.keys.find(a_start.pack + "|" + a_start.quest);
			if (it == a_data.keys.end() || !a_speaker || a_speaker->IsDead() || a_speaker->IsInCombat()) return false;
			const auto quest = RE::TESForm::LookupByID<RE::TESQuest>(it->second);
			const auto info = TopicInfo(a_start.info, quest);
			return Running(quest) && info && info->objConditions.IsTrue(a_speaker, RE::PlayerCharacter::GetSingleton());
		}

		// Stop only our quest. Skyrim releases its aliases and returns each actor to their usual packages.
		// This also cleans up aliases kept by a save made while following.
		void StopFollowing(const char* a_notice = nullptr)
		{
			g_escort.reset();
			const auto q = FollowForm<RE::TESQuest>(kFollowQuest);
			if (Running(q)) q->Stop();
			if (a_notice) Notify(a_notice);
		}

		bool DialogueOpen()
		{
			const auto ui = RE::UI::GetSingleton();
			return ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
		}

		bool MeetingBusy()
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			return !player || player->IsDead() || player->IsInCombat() || Scene::PlayerThreadRunning() || g_pending || g_menu ||
				!g_summonLaunch.expired();
		}

		// A start OStim never binds would keep g_pending forever (every later start refused until a load): OStim dropped
		// it after its dialogue wait, or the thread's metadata couldn't be read. Only an UNBOUND start expires; a bound one
		// keeps its completion record until its story ends. OStim waits for the dialogue to close before it starts, so the
		// quiet time counts from the last look that saw no dialogue open and no player scene running.
		constexpr auto kUnboundAfter = std::chrono::seconds(30);
		constexpr auto kUnboundQuiet = std::chrono::seconds(10);
		constexpr auto kUnboundLook = std::chrono::seconds(5);

		void WatchUnbound(const std::string& a_run, std::uint64_t a_generation)
		{
			std::thread([run = a_run, a_generation]() {
				std::this_thread::sleep_for(kUnboundLook);
				const auto tasks = SKSE::GetTaskInterface();
				if (!tasks) return;
				tasks->AddTask(g_events.Guard(a_generation, [run, a_generation]() {
					if (!g_pending || !g_pending->launch.WaitingFor(run) || g_pending->generation != a_generation) return;   // bound, ended or replaced
					const auto now = std::chrono::steady_clock::now();
					if (DialogueOpen() || Scene::PlayerThreadRunning()) g_pending->busy = now;
					if (now - g_pending->since < kUnboundAfter || now - g_pending->busy < kUnboundQuiet) return WatchUnbound(run, a_generation);
					logger::warn("quests: run {}: OStim never started the scene of story {}; the start is given up",
						run, g_pending->launch.FailureScript({}));
					Scene::ClearPendingScript(run);
					FailRun(run);
				}));
			}).detach();
		}

		bool InDialogueScene(const RE::Actor* a_actor)
		{
			if (!a_actor) return false;
			const auto package = a_actor->GetCurrentPackage();
			return a_actor->GetCurrentScene() ||
				a_actor->GetActorRuntimeData().boolBits.any(RE::Actor::BOOL_BITS::kForceGreetingPlayer) ||
				(package && package->procedureType.get() == RE::PACKAGE_PROCEDURE_TYPE::kGreet);
		}

		const OverlayLanguage::FollowText& FollowText()
		{
			const auto game = RE::GetINISetting("sLanguage:General");
			const auto name = game && game->GetType() == RE::Setting::Type::kString ? game->GetString() : nullptr;
			return OverlayLanguage::FollowStrings(PageSettings().value("lang", "auto"), FoldId(name ? name : ""));
		}

		void RefusePlace(const Meeting& a_meeting, std::string_view a_reason, const StartDef* a_start = nullptr)
		{
			const auto& text = FollowText();
			const auto hint = OverlayLanguage::FollowHint(text, a_reason);
			const auto speaker = a_meeting.speaker.get();
			std::string message = a_start && !a_start->refuse.empty() && speaker ?
				fmt::format("{}: {}", speaker->GetDisplayFullName(), a_start->refuse) : text.unavailable;
			message += "\n\n";
			message += hint == text.findFurniture ? fmt::format(fmt::runtime(hint), a_reason.substr(3)) : std::string(hint);
			logger::info("quests: follow place for '{}' refused: {}", a_meeting.story, a_reason);
			QueueRefusalMessage(std::move(message), a_meeting.generation);
		}

		bool Within(RE::Actor* a_actor, RE::PlayerCharacter* a_player, float a_distance)
		{
			const auto world = a_player->GetWorldspace();
			return a_actor->GetWorldspace() == world && (world || a_actor->GetParentCell() == a_player->GetParentCell()) &&
				a_actor->GetDistance(a_player) <= a_distance;
		}

		std::optional<std::vector<RE::Actor*>> MeetingActors(const Meeting& a_meeting)
		{
			std::vector<RE::Actor*> actors;
			if (a_meeting.actors.empty()) return actors;  // solo story
			const auto speaker = a_meeting.speaker.get();
			const auto available = CastWith(a_meeting.story, speaker.get());
			// Recheck the remembered cast at the current place. Keep their original order and references.
			for (const auto& handle : a_meeting.actors) {
				const auto actor = handle.get();
				if (!actor || actor->IsDead() || actor->IsDisabled() || actor->IsInCombat() ||
					std::ranges::find(available, actor.get()) == available.end()) return std::nullopt;
				actors.push_back(actor.get());
			}
			return actors;
		}

		bool FollowCastBusy(const Meeting& a_meeting)
		{
			return std::ranges::any_of(a_meeting.actors, [](const auto& a_handle) {
				const auto actor = a_handle.get();
				return actor && (actor->IsInCombat() || InDialogueScene(actor.get()));
			});
		}

		void BeginFollowing(Meeting a_meeting, const std::vector<RE::Actor*>& a_actors)
		{
			const auto q = FollowForm<RE::TESQuest>(kFollowQuest);
			const auto cal = RE::Calendar::GetSingleton();
			const auto speaker = a_meeting.speaker.get();
			if (!q || !cal || !speaker || q->IsStopping() || (!Running(q) && !q->Start())) {
				Notify("They cannot follow you right now.");
				return;
			}
			// Alias 0 is the speaker. Other aliases have the same package without the dialogue.
			std::vector<RE::Actor*> followers{ speaker.get() };
			for (auto* actor : a_actors)
				if (actor != speaker.get()) followers.push_back(actor);
			for (std::uint32_t i = 0; i < followers.size(); ++i) {
				q->ForceRefIntoAlias(i, followers[i]);
				if (q->GetAliasedRef(i).get().get() != followers[i]) {
					StopFollowing("They cannot follow you right now.");
					return;
				}
				followers[i]->EvaluatePackage();
			}
			g_escort.emplace(Escort{ std::move(a_meeting), Follow::Progress{ cal->GetDaysPassed() } });
		}

		void ShowWhere()
		{
			if (!g_where || g_whereShowing || DialogueOpen()) return;
			auto meeting = *g_where;
			const auto say = FollowForm<RE::BGSMessage>(kFollowMessage);
			const auto ui = RE::UI::GetSingleton();
			if (!g_events.Accept(meeting.generation) || MeetingBusy() || !say ||
				(ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)))) {
				g_where.reset();
				return;
			}
			g_whereShowing = true;
			if (!CallMethod(say, "Show", [meeting](const Var& a_result) {
					if (!g_events.Accept(meeting.generation) || !g_where || g_where->token != meeting.token) return;
					g_where.reset();
					g_whereShowing = false;
					const auto action = Follow::Choice(a_result.IsInt() ? a_result.GetSInt() : -1);
					if (action == Follow::Action::cancel || MeetingBusy()) return;
					const auto data = Snapshot();
					const auto start = MeetingStart(*data, meeting);
					const auto speaker = meeting.speaker.get();
					const auto actors = MeetingActors(meeting);
					if (!start || !TopicAllows(*data, *start, speaker.get()) || !actors) {
						Notify("The story is unavailable here.");
						return;
					}
					if (action == Follow::Action::start)
						Play(*start, meeting.story, actors->empty(), meeting.speaker, meeting.generation, {}, &*actors);
					else if (GetSettings().followMe && start->follow && !g_escort)
						BeginFollowing(meeting, *actors);
				}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f)) {
				g_where.reset();
				g_whereShowing = false;
				Notify("The story's location choice could not open.");
			}
		}

		void PlayOrOfferFollow(const StartDef& a_start, const std::string& a_story, bool a_solo, RE::ActorHandle a_speaker,
			std::uint64_t a_generation, std::shared_ptr<EventLaunch> a_launch)
		{
			if (!Follow::OffersChoice(GetSettings().followMe, a_start.follow, !a_start.interact && a_start.on.empty()) ||
				!FollowForm<RE::TESQuest>(kFollowQuest) || !FollowForm<RE::BGSMessage>(kFollowMessage)) {
				Play(a_start, a_story, a_solo, a_speaker, a_generation, std::move(a_launch));
				return;
			}
			if (g_escort) {
				Notify("Speak to the person following you to finish or cancel the previous plan.");
				return;
			}
			if (g_where) return;
			Meeting meeting{ ++g_meetingToken, a_generation, a_start.info, a_story, a_speaker, {} };
			if (!a_solo)
				for (auto* actor : CastWith(a_story, a_speaker.get().get())) meeting.actors.push_back(actor->GetHandle());
			g_where = std::move(meeting);
			ShowWhere();
		}

		void TryPlace()
		{
			if (!g_escort || !g_escort->placeRequested || DialogueOpen()) return;
			g_escort->placeRequested = false;
			if (g_escort->checking) return;
			const auto meeting = g_escort->meeting;
			const auto data = Snapshot();
			const auto start = MeetingStart(*data, meeting);
			const auto speaker = meeting.speaker.get();
			const auto actors = MeetingActors(meeting);
			if (!start || !GetSettings().followMe || !start->follow) {
				StopFollowing("The plan to start the story was canceled.");
				return;
			}
			if (MeetingBusy() || InDialogueScene(RE::PlayerCharacter::GetSingleton()) || InDialogueScene(speaker.get()) || FollowCastBusy(meeting)) {
				RefusePlace(meeting, "busy");
				return;
			}
			if (!TopicAllows(*data, *start, speaker.get()) || !actors) {
				RefusePlace(meeting, actors ? "condition" : "nearby");
				return;
			}
			g_escort->checking = true;
			if (!CallStatic("OStimVN", "CheckScript", [meeting](const Var& a_result) {
					if (!g_events.Accept(meeting.generation) || !g_escort || g_escort->meeting.token != meeting.token) return;
					g_escort->checking = false;
					const auto current = Snapshot();
					const auto picked = MeetingStart(*current, meeting);
					const auto actor = meeting.speaker.get();
					const auto cast = MeetingActors(meeting);
					if (MeetingBusy() || DialogueOpen() || InDialogueScene(RE::PlayerCharacter::GetSingleton()) ||
						InDialogueScene(actor.get()) || FollowCastBusy(meeting)) {
						RefusePlace(meeting, "busy", picked);
						return;
					}
					if (!picked || !picked->follow || !GetSettings().followMe || !TopicAllows(*current, *picked, actor.get()) || !cast) {
						RefusePlace(meeting, cast ? "condition" : "nearby", picked);
						return;
					}
					const auto reason = a_result.IsString() ? FoldId(a_result.GetString()) : "invalid";
					if (!reason.empty()) {
						RefusePlace(meeting, reason, picked);
						return;
					}
					Play(*picked, meeting.story, cast->empty(), meeting.speaker, meeting.generation, {}, &*cast);
				}, RE::BSFixedString(meeting.story), *actors)) {
				g_escort->checking = false;
				RefusePlace(meeting, "invalid");
			}
		}

		void FollowAction(std::uint64_t a_token, Follow::Action a_action)
		{
			if (!g_escort || g_escort->meeting.token != a_token) return;
			if (a_action == Follow::Action::start) {
				g_escort->placeRequested = true;
				TryPlace();
			} else if (a_action == Follow::Action::cancel) {
				StopFollowing();
			}
		}

		struct NpcActivate
		{
			static inline REL::Relocation<bool(RE::TESNPC*, RE::TESObjectREFR*, RE::TESObjectREFR*,
				std::uint8_t, RE::TESBoundObject*, std::int32_t)> original;

			static bool Thunk(RE::TESNPC* a_npc, RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_activator,
				std::uint8_t a_activation, RE::TESBoundObject* a_object, std::int32_t a_count);
		};

		void ApplyFollowReply()
		{
			const auto ui = RE::UI::GetSingleton();
			if (!g_followReply || !ui || ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME)) return;
			const auto reply = *std::exchange(g_followReply, std::nullopt);
			if (!g_events.Accept(reply.generation)) return;
			if (reply.action != Follow::Action::talk) {
				FollowAction(reply.token, reply.action);
				return;
			}

			// Resume the original activation of this actor, even if the follow ended while the box was open.
			// Calling the saved vfunc skips our own menu and avoids firing a second activation event.
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto actor = reply.speaker.get();
			const auto npc = RE::TESForm::LookupByID<RE::TESNPC>(reply.npc);
			const auto object = reply.object ? RE::TESForm::LookupByID<RE::TESBoundObject>(reply.object) : nullptr;
			if (!player || !actor || !npc || (reply.object && !object) || player->IsDead() || actor->IsDead() ||
				actor->IsDisabled() || !actor->Is3DLoaded() || ui->GameIsPaused() || DialogueOpen() || InDialogueScene(player) ||
				InDialogueScene(actor.get()) || !Within(actor.get(), player, Follow::kLostDistance)) return;
			NpcActivate::original(npc, actor.get(), player, reply.activation, object, reply.count);
		}

		class FollowMenuCallback : public RE::IMessageBoxCallback
		{
		public:
			explicit FollowMenuCallback(FollowReply a_reply) : _reply(a_reply) {}

			void operator()(std::uint8_t a_button) override
			{
				auto reply = _reply;
				reply.action = Follow::MenuChoice(a_button);
				SKSE::GetTaskInterface()->AddTask(g_events.Guard(reply.generation, [reply]() {
					g_followReply = reply;
					ApplyFollowReply();
				}));
			}

		private:
			FollowReply _reply;
		};

		bool NpcActivate::Thunk(RE::TESNPC* a_npc, RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_activator,
			std::uint8_t a_activation, RE::TESBoundObject* a_object, std::int32_t a_count)
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto actor = a_target ? a_target->As<RE::Actor>() : nullptr;
			const auto main = RE::Main::GetSingleton();
			if (player && a_activator == player && actor && main && main->GetMainRuntimeData().threadID == GetCurrentThreadId() &&
				g_escort && g_escort->meeting.speaker == actor->GetHandle() && GetSettings().followMe &&
				g_events.Accept(g_escort->meeting.generation) && !FollowCastBusy(g_escort->meeting) &&
				!actor->IsDead() && !actor->IsDisabled() && !actor->IsInCombat() && actor->CanTalkToPlayer() &&
				!(player->IsSneaking() && actor->CanPickpocket()) && !InDialogueScene(player) && !InDialogueScene(actor) &&
				Running(FollowForm<RE::TESQuest>(kFollowQuest)) && !g_where && !g_followReply && !MeetingBusy() &&
				CanOpenGameplayMessage()) {
				const auto& meeting = g_escort->meeting;
				const auto& text = FollowText();
				RE::BSTArray<RE::BSString> buttons;
				for (const auto label : text.buttons) buttons.emplace_back(label);
				RE::BSTSmartPointer<RE::IMessageBoxCallback> callback{ new FollowMenuCallback({
					meeting.token, meeting.generation, meeting.speaker, a_npc->GetFormID(),
					a_object ? a_object->GetFormID() : 0, a_activation, a_count
				}) };
				if (RE::MessageBoxMenu::Create(RE::BSString(text.title), callback, 0,
						RE::WARNING_TYPES::kDefault, RE::UI_DEPTH_PRIORITY::kMessage, buttons)) return true;
			}
			return original(a_npc, a_target, a_activator, a_activation, a_object, a_count);
		}

		void CheckFollowing()
		{
			if (!g_escort) return;
			const auto cal = RE::Calendar::GetSingleton();
			const auto player = RE::PlayerCharacter::GetSingleton();
			const auto q = FollowForm<RE::TESQuest>(kFollowQuest);
			if (!cal || !player || !player->GetParentCell() || !q) return;
			const auto ui = RE::UI::GetSingleton();
			if (ui && (ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::SleepWaitMenu::MENU_NAME))) return;
			bool separated = false;
			bool unavailable = !Running(q);
			bool combat = false;
			const auto check = [&](const RE::ActorHandle& a_handle) {
				const auto actor = a_handle.get();
				if (!actor || actor->IsDead() || actor->IsDisabled()) { unavailable = true; return; }
				combat = combat || actor->IsInCombat();
				separated = separated || !Within(actor.get(), player, Follow::kLostDistance);
			};
			check(g_escort->meeting.speaker);
			for (const auto& actor : g_escort->meeting.actors) check(actor);
			if (!GetSettings().followMe || unavailable)
				StopFollowing("The plan to start the story was canceled.");
			else if (combat)
				StopFollowing("The actors stopped following because of combat.");
			else if (g_escort->progress.Expired(cal->GetDaysPassed()))
				StopFollowing("The actors stopped following after a day.");
			else if (g_escort->progress.Separated(separated, std::chrono::steady_clock::now()))
				StopFollowing("The actors stopped following after falling behind.");
		}

		// The story menu keeps the same references CheckScript saw, including any newly placed cast.
		void ShowMenu(const StartDef& a_s, RE::ActorHandle a_actor, std::vector<StoryOption> a_stories,
			std::uint64_t a_generation, Summon::Refs a_refs)
		{
			Menu m{ ++g_menuToken, a_s.pack + "|" + a_s.quest + "|" + a_s.id, a_s.info, a_actor,
				std::move(a_stories), a_generation, std::move(a_refs) };
			json items = json::array();
			for (const auto& option : m.stories) {
				const auto sc = Scripts::Get(Scripts::Story(option.story));
				std::string title = option.story;
				if (sc.is_object() && sc.contains("title")) {
					const auto& t = sc["title"];
					if (t.is_string()) title = t.get<std::string>();
					else if (t.is_object() && t.contains("en") && t["en"].is_string()) title = t["en"].get<std::string>();
				}
				items.push_back({ { "story", option.story }, { "title", title } });
			}
			const auto actor = a_actor.get();
			const auto token = m.token;
			logger::info("quests: '{}': a menu of {} stories", a_s.id, m.stories.size());
			g_menu = std::move(m);
			View::Show("story menu");
			View::SetCursor(true, "story menu");
			View::Send(json{ { "type", "menu" }, { "data", { { "token", token }, { "title", "Which story do you want to play?" }, { "who", actor ? std::string(actor->GetDisplayFullName()) : std::string() }, { "scene", Scene::Active() }, { "items", items } } } }.dump());
		}

		void PlayOption(const StartDef& a_start, const StoryOption& a_option, RE::ActorHandle a_actor,
			std::uint64_t a_generation, std::shared_ptr<EventLaunch> a_launch, Summon::Refs a_refs)
		{
			if (!a_option.cast) {
				PlayOrOfferFollow(a_start, a_option.story, a_option.solo, a_actor, a_generation, std::move(a_launch));
				return;
			}
			std::vector<RE::Actor*> cast;
			for (const auto& h : *a_option.cast) {
				const auto a = h.get();
				if (!a || !a->Is3DLoaded() || a->IsDead() || a->IsDisabled()) {
					logger::warn("summon: start '{}': a member of the checked cast is unavailable", a_start.id);
					Summon::Finish(a_refs, false);
					return;
				}
				cast.push_back(a.get());
			}
			Play(a_start, a_option.version, a_option.solo, a_actor, a_generation, std::move(a_launch), &cast, std::move(a_refs));
		}

		struct StoryCheck
		{
			StartDef start;
			RE::ActorHandle actor;
			std::string who, firstWhy, firstVersion, story;
			std::size_t next = 0;
			std::deque<std::string> versions;
			std::vector<StoryOption> fit;
			std::uint64_t generation;
			std::shared_ptr<EventLaunch> launch;
			Summon::Refs summons;
			bool exact = false;
		};

		void TryNextStory(const std::shared_ptr<StoryCheck>& a_check)
		{
			auto& t = *a_check;
			if (!g_events.Accept(t.generation)) return;
			if (t.launch && !t.start.on.empty() && g_eventLaunch.lock() != t.launch) {
				Summon::Finish(t.summons, false);
				return;
			}
			const auto& st = t.start;
			const auto actor = t.actor.get();
			if (!actor || (t.versions.empty() && t.next >= st.stories.size()) || (!st.menu && !t.fit.empty())) {
				if (t.fit.empty() || !actor) {
					const auto why = t.firstWhy.empty() ? "the actor is gone" : t.firstWhy;
					logger::info("quests: no story of '{}' can play now: {}", st.id, why);
					Summon::Finish(t.summons, false);
					RefuseStart(st, actor.get(), t.who, why, t.generation, t.firstVersion);
				} else if (st.menu && t.fit.size() > 1) ShowMenu(st, t.actor, std::move(t.fit), t.generation, std::move(t.summons));
				else PlayOption(st, t.fit[0], t.actor, t.generation, t.launch, std::move(t.summons));
				return;
			}
			if (t.versions.empty()) {
				t.story = Scripts::CanonicalId(st.stories[t.next++]);
				const auto versions = t.exact && Scripts::Story(t.story) == t.story ? Scripts::Versions(t.story) : std::vector{ t.story };
				t.versions.assign(versions.begin(), versions.end());
				if (t.versions.empty()) t.versions.push_back(t.story);
			}
			auto version = std::move(t.versions.front());
			t.versions.pop_front();
			const bool solo = Solo(version, t.exact);
			const auto cast = solo ? std::vector<RE::Actor*>{} : t.exact ?
				CastWithSummons(st, version, actor.get(), t.summons) : CastWith(version, actor.get());
			StoryOption option{ t.story, version, solo };
			if (t.exact) {
				option.cast.emplace();
				for (auto* a : cast) option.cast->push_back(a->GetHandle());
			}
			// a story that travels first (Play: osv.destination.<the id it plays>) has its furniture checked at the
			// destination by StartAtDestination, not here (DestinationRoute.h SourceCheck)
			const auto& routed = t.exact ? version : t.story;
			const auto check = SourceCheck(Scripts::GetFlag("osv.destination." + routed), Scripts::IsWatch(routed));
			const bool ok = CallStatic("OStimVN", std::string(check).c_str(), [a_check, option = std::move(option)](const Var& a_result) {
				auto& t = *a_check;
				if (!g_events.Accept(t.generation)) return;
				const auto why = a_result.IsString() ? std::string(a_result.GetString()) : std::string("invalid");
				if (why.empty()) {
					t.fit.push_back(option);
					t.versions.clear();
				} else {
					if (t.exact) {
						const auto reason = why == "scenes" || why == "sexes" ?
							"no available opening scene matches the cast (" + why + ")" : why;
						logger::warn("summon: start '{}': story '{}' cannot play: {}", t.start.id, option.version, reason);
					}
					if (t.firstWhy.empty()) {
						t.firstWhy = why;
						t.firstVersion = option.version;
					}
				}
				TryNextStory(a_check);
			}, RE::BSFixedString(version), cast);
			if (!ok) {
				logger::error("quests: OStimVN.{} could not be called (is Scripts/OStimVN.pex installed?)", check);
				Summon::Finish(t.summons, false);
			}
		}
	}

	namespace detail
	{
		void OnStart(const StartDef& a_s, RE::Actor* a_speaker, std::uint64_t a_generation)
		{
			if (!g_events.Accept(a_generation)) return;
			if (a_s.stories.empty() && !a_s.summon) {
				ApplyEnd(a_s, a_speaker);
				return;
			}
			if (!a_speaker || !g_summonLaunch.expired()) return;
			const bool exact = a_s.summon.has_value() || (Summon::HasNamed(a_s.pack) &&
				std::ranges::any_of(a_s.stories, [&](const auto& story) {
					return std::ranges::any_of(Scripts::Versions(story), [&](const auto& version) {
						return std::ranges::any_of(Scripts::CastOrder(version), [&](const auto& key) {
							return Summon::Named(a_s.pack, key) != nullptr;
						});
					});
				}));
			if (exact && (g_pending || g_menu || Scene::PlayerThreadRunning())) return;
			auto t = std::make_shared<StoryCheck>();
			t->start = a_s;
			t->actor = a_speaker->GetHandle();
			t->who = a_speaker->GetDisplayFullName();
			t->generation = a_generation;
			t->exact = exact;
			if (exact || !a_s.on.empty()) t->launch = std::make_shared<EventLaunch>(EventLaunch{ a_s.info });
			if (exact) g_summonLaunch = t->launch;
			if (!a_s.on.empty()) g_eventLaunch = t->launch;
			logger::info("quests: '{}' ({} / {}): {} with {}", a_s.id, a_s.pack, a_s.quest, a_s.menu ? "a menu of its stories" : "its story", t->who);
			if (!a_s.summon) return TryNextStory(t);
			Summon::Spawn(*a_s.summon, a_s.pack, a_s.id, [t](Summon::Refs refs, std::string why) {
				if (!g_events.Accept(t->generation)) return;
				const auto actor = t->actor.get();
				if (!why.empty()) {
					RefuseStart(t->start, actor.get(), t->who, why, t->generation);
					return;
				}
				if (t->start.stories.empty()) {
					Summon::Park(refs);
					ApplyEnd(t->start, actor.get());
					return;
				}
				t->summons = std::move(refs);
				TryNextStory(t);
			});
		}
	}

	namespace
	{
		// the effect landed on the actor: its conditions (on the spell's effect, the start's "shows when") pass?
		bool EffectConditions(const StartDef& a_s, RE::Actor* a_target, RE::TESObjectREFR* a_caster)
		{
			const auto sp = a_s.spell ? RE::TESForm::LookupByID<RE::SpellItem>(a_s.spell) : nullptr;
			if (!sp) return true;
			for (const auto e : sp->effects)
				if (e && e->baseEffect && e->baseEffect->GetFormID() == a_s.info) return e->conditions.IsTrue(a_target, a_caster);
			return true;
		}

		// ---------------------------------------------------------------- event starts
		// the clock of the "hour" events: the game days passed at the last look (-1: not yet, after a load)
		double g_lastDays = -1.0;

		// the game is free for a story: no OStim scene, no story waiting, no menu, no dialogue, the player not in a fight
		bool FreeForEvent()
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto ui = RE::UI::GetSingleton();
			if (!pc || !pc->Get3D() || !pc->GetParentCell()) return false;
			if (Scene::PlayerThreadRunning() || g_pending || g_menu || g_where || !g_eventLaunch.expired() || !g_summonLaunch.expired()) return false;
			if (ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME))) return false;
			return !pc->IsInCombat() && !pc->IsDead();
		}

		// the "script" event's start that is being checked ("checking") or waits for / plays its scene (its run id), or ""
		std::string ScriptEventUnderWay(const std::string& a_pack, const std::string& a_event)
		{
			const auto d = Snapshot();
			const auto same = [&](RE::FormID a_start) {
				const auto it = d->starts.find(a_start);
				return it != d->starts.end() && it->second.on == "script" && it->second.pack == a_pack && it->second.event == a_event;
			};
			if (g_pending && same(g_pending->info)) return "run " + g_pending->launch.run;
			if (const auto launch = g_eventLaunch.lock(); launch && same(launch->start)) return "checking";
			return {};
		}

		// the conditions of an event start, on its actor (or the player) against the player
		bool EventConditions(const StartDef& a_s, RE::TESObjectREFR* a_subject)
		{
			const auto mgef = RE::TESForm::LookupByID<RE::EffectSetting>(a_s.info);
			const auto pc = RE::PlayerCharacter::GetSingleton();
			return mgef && a_subject && mgef->conditions.IsTrue(a_subject, pc);
		}

		bool StageOnly(const StartDef& a_s)
		{
			const auto& e = a_s.onEnd;
			if (!a_s.parallelStages || !a_s.stories.empty() || a_s.summon || !e.is_object()) return false;
			for (const auto& [key, _] : e.items())
				if (key != "stage" && key != "quests") return false;
			return (e.contains("stage") && e["stage"].is_number_integer()) ||
			       (e.contains("quests") && e["quests"].is_object() && !e["quests"].empty());
		}

		// Check conditions before dispatching any effects. Stage changes can run asynchronously in Papyrus.
		// a_only: starts to try, empty = all of the kind
		void FireEvent(const std::string& a_kind, const std::set<RE::FormID>& a_only, std::uint64_t a_generation,
			const std::string& a_pack = {}, const std::string& a_name = {})
		{
			if (!FreeForEvent()) {
				logger::info("quests: event '{}': the game is busy (a scene, a menu, a fight): no event start", a_kind);
				return;
			}
			const auto d = Snapshot();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			std::vector<std::pair<const StartDef*, RE::ActorHandle>> stages;
			std::pair<const StartDef*, RE::ActorHandle> first{};
			for (const auto& [fid, s] : d->starts) {
				if (s.on != a_kind || (!a_only.empty() && !a_only.contains(fid))) continue;
				if (a_kind == "script" && (s.pack != a_pack || s.event != a_name)) continue;
				const bool stageOnly = StageOnly(s);
				if (!stageOnly && first.first) continue;
				RE::Actor* subject = pc;
				if (!s.npc.empty()) {
					subject = ActorOf(s.pack, s.npc);
					if (!subject || subject->IsDead()) continue;   // the actor is not near: not now
				}
				if (!EventConditions(s, subject)) continue;
				if (stageOnly) stages.emplace_back(&s, subject->GetHandle());
				else first = { &s, subject->GetHandle() };
			}
			const auto fire = [&](const StartDef& s, RE::ActorHandle a_subject) {
				const auto subject = a_subject.get();
				if (!subject) return;
				logger::info("quests: event '{}': start '{}' ({} / {}) fires", a_kind, s.id, s.pack, s.quest);
				OnStart(s, subject.get(), a_generation);
			};
			for (const auto& [start, subject] : stages) fire(*start, subject);
			if (first.first) fire(*first.first, first.second);
		}

		constexpr int kEventRetries = 3;   // a kind's look waits again while another event's story check runs

		void ArmEvent(QuestEventQueue::Kind a_kind, std::uint64_t a_generation, int a_try);

		// an event came: look a few seconds later (after the load screen or the wake-up), on the game thread. Each kind
		// waits in its own slot; a second event of the same kind joins the waiting look (QuestEventQueue).
		void QueueEvent(QuestEventQueue::Kind a_kind, const std::string& a_name, QuestEventQueue::Due a_due, int a_try = 0)
		{
			const auto d = Snapshot();
			if (std::ranges::none_of(d->starts, [&](const auto& p) { return p.second.on == a_name; })) return;
			if (const auto generation = g_events.Reserve(a_kind, a_due)) ArmEvent(a_kind, *generation, a_try);
		}

		const char* EventName(QuestEventQueue::Kind a_kind)
		{
			return a_kind == QuestEventQueue::kArrive ? "arrive" : a_kind == QuestEventQueue::kWake ? "wake" : "hour";
		}

		void ArmEvent(QuestEventQueue::Kind a_kind, std::uint64_t a_generation, int a_try)
		{
			std::thread([a_kind, a_generation, a_try]() {
				std::this_thread::sleep_for(std::chrono::seconds(3));
				const auto fire = [a_kind, a_generation, a_try]() {
					auto due = g_events.Take(a_kind, a_generation);
					if (!due) return;
					const std::string name = EventName(a_kind);
					// another event's story check is still running (a few frames): look again, so this kind isn't lost.
					// A story already waiting or playing keeps the one player scene: then this kind is busy, as before.
					if (!g_eventLaunch.expired() && !g_pending && a_try < kEventRetries) {
						logger::info("quests: event '{}': another event start is being checked; looking again", name);
						QueueEvent(a_kind, name, std::move(*due), a_try + 1);
						return;
					}
					std::set<RE::FormID> only;
					if (!due->all) only.insert(due->only.begin(), due->only.end());
					FireEvent(name, only, a_generation);
				};
				if (const auto t = SKSE::GetTaskInterface()) t->AddTask(fire);
				else g_events.Take(a_kind, a_generation);
			}).detach();
		}

		// the clock: the "hour" starts whose hour came since the last look (once per game day each)
		void CheckClock()
		{
			const auto cal = RE::Calendar::GetSingleton();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!cal || !pc || !pc->GetParentCell()) return;
			const double now = cal->GetDaysPassed();
			const double last = g_lastDays;
			g_lastDays = now;
			if (last < 0.0 || now <= last || now - last > 1.0) return;   // a load, or a jump of a day or more (no flood)
			const auto d = Snapshot();
			std::set<RE::FormID> due;
			for (const auto& [fid, s] : d->starts) {
				if (s.on != "hour" || s.at < 0) continue;
				double at = std::floor(last) + s.at / 24.0;
				if (at <= last) at += 1.0;
				if (at <= now) due.insert(fid);
			}
			if (!due.empty()) QueueEvent(QuestEventQueue::kHour, "hour", QuestEventQueue::Due{ false, { due.begin(), due.end() } });
		}

		class EventSink :
			public RE::BSTEventSink<RE::TESActorLocationChangeEvent>,
			public RE::BSTEventSink<RE::TESSleepStopEvent>
		{
		public:
			static EventSink* Get()
			{
				static EventSink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESActorLocationChangeEvent* a_e, RE::BSTEventSource<RE::TESActorLocationChangeEvent>*) override
			{
				if (a_e && a_e->actor && a_e->actor->IsPlayerRef() && a_e->newLoc != a_e->oldLoc) QueueEvent(QuestEventQueue::kArrive, "arrive", { true, {} });
				return RE::BSEventNotifyControl::kContinue;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESSleepStopEvent*, RE::BSTEventSource<RE::TESSleepStopEvent>*) override
			{
				QueueEvent(QuestEventQueue::kWake, "wake", { true, {} });
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		class Sink :
			public RE::BSTEventSink<RE::TESTopicInfoEvent>,
			public RE::BSTEventSink<RE::TESMagicEffectApplyEvent>,
			public RE::BSTEventSink<RE::TESQuestStageEvent>,
			public RE::BSTEventSink<RE::TESQuestStartStopEvent>,
			public RE::BSTEventSink<RE::TESCombatEvent>,
			public RE::BSTEventSink<RE::MenuOpenCloseEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent* a_e, RE::BSTEventSource<RE::TESTopicInfoEvent>*) override
			{
				if (!a_e) return RE::BSEventNotifyControl::kContinue;
				const auto generation = g_events.Capture();
				if (!generation) return RE::BSEventNotifyControl::kContinue;
				using TopicEvent = RE::TESTopicInfoEvent::TopicInfoEventType;
				const auto ref = a_e->speakerRef.get();
				const auto actor = ref ? ref->As<RE::Actor>() : nullptr;
				// The shared follow INFOs belong to OStimVN.esp, outside the story-pack start lookup.
				if (a_e->type.get() == TopicEvent::kTopicEnd && g_escort && actor && g_escort->meeting.speaker == actor->GetHandle()) {
					for (std::size_t i = 0; i < kFollowInfos.size(); ++i) {
						if (a_e->topicInfoFormID != RuntimeId(fmt::format("{:06X}", kFollowInfos[i]), "OStimVN.esp")) continue;
						const auto token = g_escort->meeting.token;
						SKSE::GetTaskInterface()->AddTask(g_events.Guard(*generation, [i, token]() { FollowAction(token, Follow::Topic(i)); }));
						return RE::BSEventNotifyControl::kContinue;
					}
				}
				const auto d = Snapshot();
				const auto it = d->starts.find(a_e->topicInfoFormID);
				if (it == d->starts.end() || it->second.interact || !it->second.on.empty()) return RE::BSEventNotifyControl::kContinue;
				const auto& def = it->second;
				const auto flags = def.onEnd.find("flags");
			const bool flagsAtTopicBegin = def.stories.empty() && !def.summon &&
				flags != def.onEnd.end() && flags->is_object() && !flags->empty();
				if (a_e->type.get() == TopicEvent::kTopicBegin && flagsAtTopicBegin) {
					// Skyrim can evaluate linked INFOs before the task queued at topic end runs.
					// Apply only the flags here and update their ESP globals before returning to dialogue.
					auto apply = g_events.Guard(*generation, [sets = *flags]() {
						if (!Scripts::ApplySets(sets, false).empty()) RefreshGates();
					});
					const auto main = RE::Main::GetSingleton();
					if (main && main->GetMainRuntimeData().threadID == GetCurrentThreadId()) apply();
					else SKSE::GetTaskInterface()->AddTask(std::move(apply));
					return RE::BSEventNotifyControl::kContinue;
				}
				if (a_e->type.get() != TopicEvent::kTopicEnd) return RE::BSEventNotifyControl::kContinue;
				const RE::ActorHandle h = actor ? actor->GetHandle() : RE::ActorHandle();
				auto start = def;
				if (flagsAtTopicBegin) start.onEnd.erase("flags");   // relative changes must run only once
				SKSE::GetTaskInterface()->AddTask(g_events.Guard(*generation, [start, h, generation = *generation]() {
					OnStart(start, h.get().get(), generation);
				}));
				return RE::BSEventNotifyControl::kContinue;
			}
			// an Interact start's prompt: its perk entry casts the start's spell from the player on the actor, and the
			// spell's one effect lands on them
			RE::BSEventNotifyControl ProcessEvent(const RE::TESMagicEffectApplyEvent* a_e, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override
			{
				if (!a_e || !a_e->magicEffect) return RE::BSEventNotifyControl::kContinue;
				const auto d = Snapshot();
				const auto it = d->starts.find(a_e->magicEffect);
				if (it == d->starts.end() || !it->second.interact) return RE::BSEventNotifyControl::kContinue;
				const auto caster = a_e->caster.get();
				if (!caster || !caster->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				const auto target = a_e->target.get();
				const auto actor = target ? target->As<RE::Actor>() : nullptr;
				if (!actor || actor->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
				const RE::ActorHandle h = actor->GetHandle();
				const auto start = it->second;
				const auto player = caster->GetHandle();
				const auto generation = g_events.Capture();
				if (!generation) return RE::BSEventNotifyControl::kContinue;
				SKSE::GetTaskInterface()->AddTask(g_events.Guard(*generation, [start, h, player, generation = *generation]() {
					const auto a = h.get();
					const auto pc = player.get();
					if (!a) return;
					// a spell cast at someone the start isn't for (its conditions are on the effect)
					if (!EffectConditions(start, a.get(), pc.get())) {
						logger::info("quests: '{}' cast at {}: its conditions don't pass", start.id, a->GetDisplayFullName());
						const auto text = std::string(a->GetDisplayFullName()) + " doesn't react.";
						if (start.dialogueRefusals) QueueRefusalMessage(text, generation);
						else Notify(text);
						return;
					}
					OnStart(start, a.get(), generation);
				}));
				return RE::BSEventNotifyControl::kContinue;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_e, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
			{
				if (a_e) Queue(a_e->formID);
				return RE::BSEventNotifyControl::kContinue;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStartStopEvent* a_e, RE::BSTEventSource<RE::TESQuestStartStopEvent>*) override
			{
				if (a_e) Queue(a_e->formID);   // started: objectives and powers; stopped: the powers go
				return RE::BSEventNotifyControl::kContinue;
			}

			RE::BSEventNotifyControl ProcessEvent(const RE::TESCombatEvent* a_e, RE::BSTEventSource<RE::TESCombatEvent>*) override
			{
				if (!a_e || !a_e->actor || a_e->newState.get() != RE::ACTOR_COMBAT_STATE::kCombat) return RE::BSEventNotifyControl::kContinue;
				const auto actor = a_e->actor->As<RE::Actor>();
				const auto target = a_e->targetActor ? a_e->targetActor->As<RE::Actor>() : nullptr;
				if (const auto gen = g_events.Capture(); gen && g_escort && actor) {
					const auto token = g_escort->meeting.token;
					const auto h = actor->GetHandle();
					const auto other = target ? target->GetHandle() : RE::ActorHandle();
					SKSE::GetTaskInterface()->AddTask(g_events.Guard(*gen, [token, h, other]() {
						if (!g_escort || g_escort->meeting.token != token) return;
						const auto& meeting = g_escort->meeting;
						if (h == meeting.speaker || other == meeting.speaker ||
							std::ranges::find(meeting.actors, h) != meeting.actors.end() ||
							std::ranges::find(meeting.actors, other) != meeting.actors.end())
							StopFollowing("The actors stopped following because of combat.");
					}));
				}
				return RE::BSEventNotifyControl::kContinue;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
			{
				if (!a_e) return RE::BSEventNotifyControl::kContinue;
				if (a_e->menuName == RE::DialogueMenu::MENU_NAME && !a_e->opening)
					if (const auto gen = g_events.Capture())
						SKSE::GetTaskInterface()->AddTask(g_events.Guard(*gen, []() { ShowWhere(); TryPlace(); }));
				if (a_e->menuName == RE::MessageBoxMenu::MENU_NAME && !a_e->opening && g_followReply)
					SKSE::GetTaskInterface()->AddTask(g_events.Guard(g_followReply->generation, []() { ApplyFollowReply(); }));
				if (a_e->menuName == RE::SleepWaitMenu::MENU_NAME && g_escort) {
					const auto cal = RE::Calendar::GetSingleton();
					if (cal && a_e->opening) g_escort->restStarted = cal->GetDaysPassed();
					else if (cal && g_escort->restStarted) {
						const bool rested = Follow::LongRest(*g_escort->restStarted, cal->GetDaysPassed());
						g_escort->restStarted.reset();
						if (rested) StopFollowing("The actors stopped following while you rested.");
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}

		private:
			static void Queue(RE::FormID a_quest)
			{
				const auto d = Snapshot();
				if (!d->quests.contains(a_quest) && !d->watch.contains(a_quest)) return;
				SKSE::GetTaskInterface()->AddTask([a_quest]() { Resync(a_quest); });
				QueueLookAgain(a_quest);
			}
		};
	}

	void Register()
	{
		const auto src = RE::ScriptEventSourceHolder::GetSingleton();
		if (!src) {
			logger::error("quests: no script event source: quest dialogue won't start stories");
			return;
		}
		src->AddEventSink<RE::TESTopicInfoEvent>(Sink::Get());
		src->AddEventSink<RE::TESMagicEffectApplyEvent>(Sink::Get());
		src->AddEventSink<RE::TESQuestStageEvent>(Sink::Get());
		src->AddEventSink<RE::TESQuestStartStopEvent>(Sink::Get());
		src->AddEventSink<RE::TESCombatEvent>(Sink::Get());
		if (const auto ui = RE::UI::GetSingleton()) {
			ui->AddEventSink<RE::MenuOpenCloseEvent>(Sink::Get());
			REL::Relocation<std::uintptr_t> npcVtable{ RE::TESNPC::VTABLE[0] };
			NpcActivate::original = npcVtable.write_vfunc(0x37, NpcActivate::Thunk);  // TESNPC::Activate
		}
		// event starts: arriving somewhere, waking up, and a clock for the hours (every 5 seconds, on the game thread)
		src->AddEventSink<RE::TESActorLocationChangeEvent>(EventSink::Get());
		src->AddEventSink<RE::TESSleepStopEvent>(EventSink::Get());
		std::thread([]() {
			for (;;) {
				std::this_thread::sleep_for(std::chrono::seconds(5));
				if (const auto t = SKSE::GetTaskInterface()) t->AddTask([]() {
					if (!g_events.Capture()) return;
					CheckFollowing();
					ShowWhere();
					TryPlace();
					CheckClock();
				});
			}
		}).detach();
	}

	bool QueueTestRefusal(std::string a_text)
	{
		const auto generation = g_events.Capture();
		if (!generation) return false;
		QueueRefusalMessage(std::move(a_text), *generation);
		return true;
	}

	void OnPreLoad()
	{
		g_events.SetLoading(true);
		g_resync.Clear();
		g_refusalMessages.clear();
		g_refusalPollQueued = false;
		ClearRefusalSubtitle();
		g_where.reset();
		g_whereShowing = false;
		g_escort.reset();  // the destination save's aliases are cleared in OnGameLoaded
		g_followReply.reset();
		g_eventLaunch.reset();
		g_summonLaunch.reset();
		if (g_pending) {
			const auto script = g_pending->launch.FailureScript(g_pending->playing);
			Scripts::CaptureDroppedRun(script, g_pending->launch.run);
			// the held actors belong to the game being left; the loaded one gets no call for them
			if (!g_pending->held.empty()) logger::info("quests: run {}: the cast hold ends with the load", g_pending->launch.run);
		}
		g_pending.reset();
		g_menu.reset();
	}

	void OnGameLoaded()
	{
		const auto follow = FollowForm<RE::TESQuest>(kFollowQuest);
		if (Running(follow)) StopFollowing("The plan to start the story was canceled on load.");
		g_pending.reset();
		g_menu.reset();
		g_lastDays = -1.0;   // the clock starts again from the loaded game's time
		GrantPerks();
		RefreshGates();

		const auto d = Snapshot();
		for (const auto& [_, q] : d->quests) {
			Sync(q);
			CheckAfter(q);
		}
		g_events.SetLoading(false);
	}

	bool FireQuestEvent(const std::string& a_pack, const std::string& a_event)
	{
		const auto tasks = SKSE::GetTaskInterface();
		if (!tasks || a_pack.empty() || a_event.empty()) return false;
		const auto generation = g_events.Capture();
		const auto names = Snapshot()->eventNames.Resolve(a_pack, a_event);
		if (!generation || !names) return false;
		tasks->AddTask([pack = names->first, event = names->second, generation = *generation]() {
			if (!g_events.Accept(generation)) return;
			// a story mod fires the same event again while its start is still being checked, waiting for OStim or playing
			// (a booking's retry): the start under way stands; the repeat is dropped quietly, with no refusal
			if (const auto run = ScriptEventUnderWay(pack, event); !run.empty()) {
				logger::info("quests: event '{}' of {}: its start is under way ({}); the repeat is ignored", event, pack, run);
				return;
			}
			RefreshGates();   // the caller may just have changed a flag
			FireEvent("script", {}, generation, pack, event);
		});
		return true;
	}

	void StopStoryEscort() { StopFollowing(); }

	void ReleaseStoryEscort(const std::vector<RE::ActorHandle>& a_cast, const RE::ActorHandle& a_speaker)
	{
		if (!g_escort) return;
		const auto& meeting = g_escort->meeting;
		if (Follow::StoryUsesEscort<RE::ActorHandle>(meeting.speaker, meeting.actors, a_speaker, a_cast))
			StopFollowing();
	}

	bool BindRun(const std::string& a_run, std::uint64_t a_epoch, const std::string& a_script,
		const std::vector<RE::ActorHandle>& a_cast)
	{
		if (!g_pending || !g_pending->launch.WaitingFor(a_run) ||
			Scripts::Story(a_script) != Scripts::Story(g_pending->launch.story)) return false;
		g_pending->launch.sceneEpoch = a_epoch;
		g_pending->playing = a_script;
		ReleaseStoryEscort(a_cast, g_pending->actor);
		ReleaseHold(*g_pending, "the scene started");
		logger::info("quests: run {}: bound to the scene (story {})", a_run, a_script);
		Transform::StoryStarted(g_pending->actor.get().get());
		return true;
	}

	bool SelectRunScript(const std::string& a_run, const std::string& a_script)
	{
		return g_pending && g_pending->launch.Select(a_run, a_script);
	}

	bool CanStartRun(const std::string& a_run, const std::string& a_script)
	{
		return g_pending && g_pending->launch.CanStart(a_run, a_script);
	}

	void FailRun(const std::string& a_run, const std::string& a_known)
	{
		if (!g_pending || !g_pending->launch.WaitingFor(a_run)) return;
		ReleaseHold(*g_pending, "the start failed");
		const auto script = g_pending->launch.FailureScript(a_known);
		const auto run = g_pending->launch.run;
		Summon::Finish(g_pending->summons, false, true);
		g_pending.reset();
		logger::info("quests: run {}: the start failed (story {})", run, script);
		Scripts::SendRunEnd(script, run, -1.0f);
	}

	void RefusedAtDestination(const std::string& a_run, const std::string& a_script, const std::string& a_why, const std::string& a_notice)
	{
		const auto dest = Scripts::GetFlag("osv.destination." + a_script);
		if (dest && !Scripts::IsWatch(a_script)) {
			// once per story and flag value: the booking keeps firing, and every try would send the player there and back
			if (g_destinationBackoff.Failed(a_script, dest)) {
				logger::warn("quests: story {} refused at its destination {:08X}: {}. Not tried again until osv.destination.{} "
					"changes or a save loads", a_script, FormIdOfFlag(dest), a_why, a_script);
				if (!a_notice.empty()) Notify(a_notice);
			}
		}
		FailRun(a_run);
	}

	void AbortBoundRun(std::uint64_t a_epoch)
	{
		if (!g_pending || !a_epoch || g_pending->launch.sceneEpoch != a_epoch) return;
		const auto run = g_pending->launch.run;
		const auto script = g_pending->playing;
		Scripts::SendRunEnd(script, run, 0.0f);
		EndRun(a_epoch, run, script, {}, false);
	}

	void EndRun(std::uint64_t a_epoch, const std::string& a_run, const std::string& a_script, const std::string& a_beat, bool a_completed, bool a_joining)
	{
		if (!g_pending || !a_epoch || g_pending->launch.sceneEpoch != a_epoch ||
			g_pending->launch.run != a_run || g_pending->playing != a_script) return;
		const auto p = *g_pending;
		g_pending.reset();
		ReleaseStoryEscort({}, p.actor);
		Transform::StoryEnded(p.actor.get().get());
		if (!a_completed) {
			Summon::Finish(p.summons, false, true);
			logger::info("quests: story {} ended early: its start's end effects wait for another try", a_script);
			return;
		}
		const auto d = Snapshot();
		const auto it = d->starts.find(p.info);
		const auto finishSummons = [&]() {
			if (a_joining) Summon::CarryToJoin(a_run, p.summons);
			else Summon::Finish(p.summons, true, true);
		};
		if (it == d->starts.end()) {
			finishSummons();
			return;
		}
		const auto& start = it->second;
		auto flags = ApplyEnd(start, p.actor.get().get(), a_beat);
		finishSummons();
		if (flags.empty()) return;
		// The callback gets its own copy of these values. A later run cannot replace them.
		auto result = RunResult::Identity(a_run, a_script);
		result.update(json{ { "pack", start.pack }, { "quest", start.quest }, { "start", start.id },
			{ "beat", a_beat }, { "flags", std::move(flags) } });
		Scripts::SendEvent("OSV_ScriptResult", result.dump(), 1.0f);
	}

	void OnMenu(std::uint64_t a_token, const std::string& a_story)
	{
		if (!g_menu || g_menu->token != a_token || !g_events.Accept(g_menu->generation)) return;
		auto m = std::move(*g_menu);
		g_menu.reset();
		if (!Scene::Active()) View::Hide("story menu closed");
		const auto it = std::ranges::find(m.stories, Scripts::CanonicalId(a_story), &StoryOption::story);
		if (a_story.empty() || it == m.stories.end()) {
			logger::info("quests: the story menu was closed: nothing plays");
			Summon::Finish(m.summons, false);
			return;
		}
		const auto d = Snapshot();
		const auto st = d->starts.find(m.info);
		if (st == d->starts.end()) return Summon::Finish(m.summons, false);
		std::shared_ptr<EventLaunch> launch;
		if (!st->second.on.empty()) {
			launch = std::make_shared<EventLaunch>(EventLaunch{ st->second.info });
			g_eventLaunch = launch;
		}
		PlayOption(st->second, *it, m.actor, m.generation, launch, std::move(m.summons));
	}

	void CancelMenu(const char* a_why)
	{
		if (!g_menu) return;
		// Magelight's Escape (or the cursor key) ended UI mode while the menu was up: without the cursor the player
		// can't pick, so the menu closes as with Esc or Cancel (the page hides it; it doesn't answer)
		logger::info("quests: the story menu loses the cursor ({})", a_why);
		View::Send(R"({"type":"menuClose","data":{}})");
		OnMenu(g_menu->token, "");
	}
}
