// OStim NG mod API: the player's thread (id 0), its current scene, navigation options, speed, auto mode, stop.
// OStim VN acts only on player threads started through its API (OStimVN.Start / StartScript, OSVTest, OSVCall): those
// are "owned". Any other player thread is ignored (no overlay, no story) unless OStimVN.ini says Show = all.
// A player thread is ours only when its own `osv:run=<id>` tag matches the pending request. OStim's C++ mod API
// can't read thread metadata, so at the start event we ask OStim's Papyrus OThread.GetMetadata(thread).
// OStim calls our event callback under its own callback mutex, from whatever thread fired the event: the callback
// only copies the event and queues the work onto the game thread (SKSE task queue).
// The rest of OSV::Scene: SceneActors.cpp (clothes, actor ops, slot sex), SceneNavigate.cpp (jumps, prop fallbacks,
// replay), SceneStart.cpp (start requests, Play, Chain) and SceneWatch.cpp (watch stories); SceneInternal.h.
#include "SceneInternal.h"
#include "Pov.h"
#include "Framing.h"
#include "QuestMarkers.h"
#include "Warmth.h"
#include "Summon.h"

namespace OSV::Scene
{
	namespace
	{
		constexpr const char* kMetaTest = "osv:test";      // ... as a dev test (OSVTest)
		std::atomic<std::uint64_t> g_stopEpoch{ 0 };   // OStim VN asked OStim to stop the scene of this epoch (SceneEnd.h)
		std::atomic<long long>     g_stopAtMs{ 0 };    // ... at this steady-clock time
		// Only the migration callback may rebind the story. The intervening end/start belong to the same run.
		bool g_swapping = false;
		json                  g_lastOStim = json::object();   // the OStim part of the last full state (game thread only)

		// OStim is closing the thread we asked it to stop: no more calls into it (SceneEnd.h)
		long long NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}
		bool Stopping() { return SceneEnd::Stopping(g_stopEpoch.load(), g_epoch.load(), NowMs() - g_stopAtMs.load()); }
		// g_script for Papyrus natives (GetPlayingScript, GetScriptVersion, the MCM), which run on VM threads: the game
		// thread publishes a copy after every change (PublishScript), readers copy it out under the lock
		std::mutex            g_scriptLock;
		std::string           g_scriptShared;        // guarded by g_scriptLock
		void PublishScript()
		{
			std::scoped_lock l(g_scriptLock);
			g_scriptShared = g_script;
		}
		std::string           g_scriptRun;           // selected for the page, cleared when its run ends
		std::string           g_playingRun;          // the Director has started this run
		std::vector<RE::ActorHandle> g_playingCast;   // kept until story end, even after OStim drops its thread
	}

	namespace detail
	{
		PendingRequest PendingCopy()
		{
			std::scoped_lock l(g_requestLock);
			return g_request;
		}

		std::map<std::string, std::uint32_t> FormIds(const std::map<std::string, RE::Actor*>& a_roles)
		{
			std::map<std::string, std::uint32_t> out;
			for (const auto& [r, a] : a_roles)
				if (a) out[r] = a->GetFormID();
			return out;
		}

		std::vector<RE::ActorHandle> ActorHandles(const std::vector<RE::Actor*>& a_actors)
		{
			std::vector<RE::ActorHandle> handles;
			handles.reserve(a_actors.size());
			for (auto* actor : a_actors) handles.push_back(actor->GetHandle());
			return handles;
		}

		std::string Str(const char* a_s) { return a_s ? std::string(a_s) : std::string(); }

		RE::FormID CellId(const RE::TESObjectREFR* a_ref)
		{
			const auto cell = a_ref ? a_ref->GetParentCell() : nullptr;
			return cell ? cell->GetFormID() : 0;
		}

		std::vector<WatchActorPose> CaptureWatchPoses(RE::FormID a_cell)
		{
			std::vector<WatchActorPose> poses;
			const auto cell = a_cell ? RE::TESForm::LookupByID<RE::TESObjectCELL>(a_cell) : nullptr;
			if (!cell) return poses;
			// Start(builder, id) does not expose the builder's cast before OStim aligns it. Snapshot eligible
			// local references without consulting LastPick; Decide retains only the actors in the new thread.
			cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (const auto actor = a_ref->As<RE::Actor>(); actor && !actor->IsPlayerRef() && actor->Is3DLoaded()) {
					poses.push_back({ actor->GetFormID(), a_cell, actor->GetPosition(), actor->GetAngle(), {} });
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return poses;
		}

		void ReportFailedStart(const std::string& a_script, const std::string& a_run, const std::string& a_questRun)
		{
			if (a_questRun.empty()) Scripts::SendRunEnd(a_script, a_run, -1.0f);
			else Quests::FailRun(a_questRun, a_script);
		}

		std::string CurrentScene(std::uint32_t a_id)
		{
			if (g_watch) return g_watchScene;
			return Str(g_thread ? g_thread->GetCurrentSceneID(a_id) : nullptr);
		}

		void SelectStory(const std::string& a_script, std::string a_run)
		{
			g_replayCast.clear();
			g_replaying = false;
			g_replayFlags.Clear();
			g_equips.Clear();   // a new run puts on its own equip objects
			g_script = a_script;
			PublishScript();
			g_scriptRun = std::move(a_run);
			if (!g_script.empty() && g_scriptRun.empty()) g_scriptRun = Scripts::NewRunId();
		}

		std::string ActorName(std::uint32_t a_formID)
		{
			const auto a = RE::TESForm::LookupByID<RE::Actor>(a_formID);
			return a ? Str(a->GetDisplayFullName()) : std::string();
		}
	}

	namespace
	{
		json PlayerInfo()
		{
			json p = json::object();
			if (const auto pc = RE::PlayerCharacter::GetSingleton()) {
				p["name"] = Str(pc->GetDisplayFullName());
				const auto race = pc->GetRace();
				p["race"] = race ? Str(race->GetName()) : std::string();
				p["formId"] = pc->GetFormID();
				if (const auto base = pc->GetActorBase()) p["female"] = base->GetSex() == RE::SEX::kFemale;
			}
			return p;
		}

		void Poll(std::uint64_t a_epoch)
		{
			std::thread([a_epoch]() {
				while (g_epoch.load() == a_epoch && g_active.load()) {
					std::this_thread::sleep_for(std::chrono::milliseconds(GetSettings().pollMs));
					if (g_epoch.load() != a_epoch) break;
					SKSE::GetTaskInterface()->AddTask([a_epoch]() {
						if (g_epoch.load() == a_epoch && g_active.load() && !Stopping()) {
							if (g_swapping || SwapBusy() || (g_join.on && !g_watch)) return;
							if (g_watch) {
								WatchTick();   // the backstop for a missed end event, and the distance
								if (g_epoch.load() != a_epoch || !g_active.load()) return;
							}
							if (!g_watch) SwapTick();   // a swap's story: the leaver's seat thread
							Camera::Tick(g_threadId.load());
							Pov::Tick(!g_watch);
							Warmth::Tick();
							Bystanders::Tick(PlayingScript());
							Push("tick", false);
						}
					});
				}
			}).detach();
		}

		class MetaCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit MetaCallback(std::function<void(bool, std::vector<std::string>)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				bool                     ok = false;
				std::vector<std::string> meta;
				if (a_result.IsNoneArray()) ok = true;   // no metadata
				else if (a_result.IsArray()) {
					ok = true;
					if (const auto arr = a_result.GetArray())
						for (const auto& v : *arr)
							if (v.IsString()) meta.emplace_back(v.GetString());
				}
				SKSE::GetTaskInterface()->AddTask([then = _then, ok, meta = std::move(meta)]() { then(ok, meta); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(bool, std::vector<std::string>)> _then;
		};
	}

	namespace detail
	{
		void ReadWatchScene(std::uint32_t a_id, std::function<void(bool, std::string)> a_then)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new StringCallback(a_then) };
			const auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(a_id));
			if (!vm || !vm->DispatchStaticCall("OThread", "GetScene", args, cb)) a_then(false, {});
		}
	}

	namespace
	{
		class SequenceStopCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			SequenceStopCallback(std::uint64_t a_epoch, std::function<void()> a_done) : _epoch(a_epoch), _done(std::move(a_done)) {}
			void operator()(RE::BSScript::Variable) override
			{
				SKSE::GetTaskInterface()->AddTask([epoch = _epoch, done = _done]() {
					if (g_epoch.load() == epoch) done();
				});
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::uint64_t         _epoch;
			std::function<void()> _done;
		};
	}

	namespace detail
	{
		// A static release asset index, queried only by the overlay and the running
		// thread. No dependency checks feed back into script placement or seating.
		std::string MissingPropPlugin(const std::string& a_scene)
		{
			if (a_scene.empty()) return {};
			static const auto assets = [] {
				std::ifstream in(GameRelative("Data/OStimVN/scene-assets.json"), std::ios::binary);
				if (!in) return json::object();
				const auto index = json::parse(in, nullptr, false);
				if (const auto scenes = index.find("scenes"); scenes != index.end() && scenes->is_object()) return *scenes;
				logger::warn("scene assets: could not read the scene asset index");
				return json::object();
			}();
			const auto scene = assets.find(Lower(a_scene));
			const auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh || scene == assets.end() || !scene->is_object()) return {};
			const auto props = scene->find("props");
			if (props == scene->end() || !props->is_array()) return {};
			for (const auto& prop : *props) {
				if (!prop.is_object()) continue;
				const auto plugin = prop.find("plugin");
				if (plugin == prop.end() || !plugin->is_string()) continue;
				const auto& name = plugin->get_ref<const std::string&>();
				if (!name.empty() && !dh->LookupLoadedModByName(name) && !dh->LookupLoadedLightModByName(name)) return name;
			}
			return {};
		}
	}

	namespace
	{
		constexpr const char* kPlayerAway = "the player";
		// the name of a cast member who is not where the player is (interior: the same cell; exterior: the same
		// worldspace, so a scene across an exterior cell border still plays) or has no 3D; "" when all are there
		std::string CastAway(const std::vector<RE::Actor*>& a_actors)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return {};
			const auto cell = pc->GetParentCell();
			const auto world = pc->GetWorldspace();
			if (!cell || !pc->Is3DLoaded()) return kPlayerAway;
			for (const auto a : a_actors) {
				if (!a || a == pc) continue;
				const bool here = world ? a->GetWorldspace() == world : a->GetParentCell() == cell;
				if (!here || !a->Is3DLoaded()) {
					const std::string name = Str(a->GetDisplayFullName());
					return name.empty() ? std::string("Someone in the scene") : name;
				}
			}
			return {};
		}

		// the start event: ask OStim for the thread's metadata, decide when it answers
		void OnStart(std::uint32_t a_id, std::uint64_t a_climaxThread)
		{
			if (a_climaxThread <= g_climaxThread) return;
			// a seated watch's own seat (SceneSeat.cpp): classified by its metadata before the watch is abandoned
			const bool seat = SeatExpects(a_id);
			if (seat) SeatStarting(a_climaxThread);
			g_climaxThread = a_climaxThread;
			if (!Climax::CurrentThread(a_climaxThread)) return;
			if (g_watch && !seat) AbandonWatch("a scene of the player started");
			const auto seq = ++g_startSeq;
			const auto then = [a_id, seq, a_climaxThread, seat](bool a_ok, const std::vector<std::string>& a_meta) {
				if (seat && SeatStarted(a_id, a_ok, a_meta)) return;   // ours: bound, or stopped when it came too late
				if (g_startSeq != seq || !Climax::CurrentThread(a_climaxThread)) {
					logger::info("scene start (thread {}): ended before its metadata came back; ignored", a_id);
					return;
				}
				if (seat && g_watch) AbandonWatch("a scene of the player started");
				Decide(a_id, a_ok, a_meta);
			};
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new MetaCallback(then) };
			const auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(a_id));
			if (!vm || !vm->DispatchStaticCall("OThread", "GetMetadata", args, cb)) {
				logger::warn("scene start (thread {}): OThread.GetMetadata could not be called (OStim's scripts?)", a_id);
				then(false, {});
			}
		}
	}

	namespace detail
	{
		void Decide(std::uint32_t a_id, bool a_metaOk, const std::vector<std::string>& a_meta, std::string a_watchScene)
		{
			const bool watch = !a_watchScene.empty();
			QuestMarkers::SetCast({});
			Bystanders::Release();   // a replacement thread supersedes any previous story
			g_threadId = a_id;
			g_active = true;
			const auto epoch = ++g_epoch;
			g_lastSent.clear();
			g_test.clear();
			g_overrides.clear();
			g_partialClothes.clear();
			g_equips.Clear();
			// Only the ID from this thread's metadata can claim a pending request.
			bool test = false;
			std::string request;
			if (a_metaOk) {
				for (const auto& m : a_meta) {
					const auto key = FoldId(m);
					if (key == kMetaTest) test = true;
					else if (key.starts_with(kMetaRun)) request = key.substr(std::strlen(kMetaRun));
				}
			}
			// the request this thread claims is taken out whole (SetPendingScript may replace it from a VM thread)
			PendingRequest req;
			bool apiStart = false;
			if (!request.empty()) {
				std::scoped_lock l(g_requestLock);
				apiStart = request == g_request.run && g_request.generation == LoadGeneration();
				if (apiStart) req = std::exchange(g_request, {});
			}
			const bool retiredRequest = !request.empty() && !apiStart;
			// the player's thread after a join (OStim's MigrateThread keeps the thread's metadata): its story is the watch's join story
			const bool joinStart = apiStart && !watch && g_join.on && request == g_join.run;
			if (joinStart) g_join = {};
			if (watch && !apiStart) {
				logger::warn("watch start (thread {}): run '{}' is no longer pending; ignored", a_id, request);
				g_active = false;
				return;
			}
			// req is empty unless apiStart
			const auto script = req.script;
			const auto questRun = req.questRun;
			const auto pendingRoles = std::move(req.roles);
			const auto pendingActors = std::move(req.actors);
			const auto pendingStart = req.start;
			// a swap's player thread (SceneSwap.cpp): the next story binds with its seat role on the leaver, by FormID
			const bool swapStart = joinStart && req.seatActor != 0;
			const auto seatActor = req.seatActor ? RE::TESForm::LookupByID<RE::Actor>(req.seatActor) : nullptr;
			g_watchCell = watch ? req.watchCell : 0;
			if (watch) g_watchPoses = std::move(req.watchPoses);
			g_roles.clear();
			g_owned = apiStart;
			g_watch = watch;
			g_watchScene = std::move(a_watchScene);
			g_watchThread = watch ? a_id : 0u;
			g_watchRun = watch ? request : std::string();
			g_watchEndBeat.clear();
			g_watchClimaxAt.reset();
			if (apiStart && test) g_test = script;
			SelectStory(script, script.empty() ? std::string() : (joinStart ? Scripts::NewRunId() : request));
			std::string metaText;
			for (const auto& m : a_meta) metaText += (metaText.empty() ? "" : ",") + m;
			logger::info("scene start (thread {}): metadata {}", a_id, a_metaOk ? "[" + metaText + "]" : std::string("unreadable"));
			if (!g_owned && !GetSettings().showAll) {
				// a scene the player or another mod started on its own: not ours
				g_active = false;
				SelectStory({});
				g_offers = json::array();
				logger::info("scene start (thread {}): not started through OStim VN, ignored (Show=api)", a_id);
				if (View::Shown()) View::Hide("scene not started through OStim VN");   // the last scene's page may still linger
				return;
			}
			const auto actors = Actors();
			if (watch) {
				std::erase_if(g_watchPoses, [&](const auto& pose) {
					return std::ranges::none_of(actors, [&](const RE::Actor* actor) { return actor->GetFormID() == pose.actor; });
				});
			}
			// OStim has the cast now. Someone not where the player is (another interior cell, or outside the player's
			// worldspace) or without 3D means the start crossed a door or a load: the scene would play in a void. Stop it.
			if (apiStart && !watch) {
				if (const auto away = CastAway(actors); !away.empty()) {
					if (joinStart) Summon::FinishJoined(request, false);
					if (swapStart) SwapLost("an actor is not with the player");
					logger::warn("scene start (thread {}): {} is not with the player (cell, worldspace or 3D); the scene is stopped", a_id, away);
					ReportFailedStart(script, request, questRun);
					SelectStory({});
					g_active = false;
					g_owned = false;
					g_offers = json::array();
					if (g_scene) g_scene->StopScene(kPlugin, a_id);
					if (View::Shown()) View::Hide("scene stopped: cast away");
					Notify(away == kPlayerAway ? std::string("The scene can't start while you move between places.") : away + " isn't here. The scene was stopped.");
					return;
				}
			}
			const auto sceneNow = CurrentScene(a_id);
			// OStim starts in the given scene only when the actors, in the order given, fulfil it (ThreadStarter.cpp);
			// otherwise it sorts them, may ask questions, and picks a random scene
			if (watch && !pendingStart.empty() && Lower(sceneNow) != Lower(pendingStart))
				logger::debug("watch start (thread {}): current scene {}, requested {}", a_id, sceneNow, pendingStart);
			else if (apiStart && !pendingStart.empty() && Lower(sceneNow) != Lower(pendingStart))
				logger::warn("scene start (thread {}): OStim did not start in {} but in {}: the actors in that order don't fulfil it (their actor types, sexes or "
							 "requirements), so OStim dropped it and ordered the actors itself", a_id, pendingStart, sceneNow);
			// a bound story is checked again with the actors OStim really started (it may have changed their order or set). A
			// story id (OStimVN.Start(builder, storyId)) plays the version that fits them. The cast as StartScript bound it
			// is kept when the actors are the same (a role keeps its actor); else it is bound on OStim's order.
			if (!g_script.empty() && g_test.empty()) {
				std::map<std::string, RE::Actor*> given;
				const bool sameCast = apiStart && pendingActors.size() == actors.size() && std::ranges::all_of(actors, [&](RE::Actor* a) {
					return std::ranges::find(pendingActors, a->GetFormID()) != pendingActors.end();
				});
				if (sameCast)
					for (const auto& [r, f] : pendingRoles)
						if (const auto a = RE::TESForm::LookupByID<RE::Actor>(f)) given[r] = a;
				const auto roles = given.empty() ? nullptr : &given;
				Scripts::Pick pick;
				if (joinStart && !sameCast) pick.why = "cast";
				else if (swapStart && !seatActor) pick.why = "seat";
				else if (swapStart) pick = Scripts::CheckSwap(g_script, actors, given, seatActor, false, true);
				else if (joinStart) pick = Scripts::CheckJoinVersion(g_script, actors, roles);
				else pick = Scripts::Choose(g_script, actors, false, roles);
				// a watch story plays only in an NPC thread, a story with the player only in the player's
				if (pick.why.empty() && Scripts::IsWatch(pick.id) != watch) pick.why = watch ? "not-watch" : "watch";
				if (!pick.why.empty()) {
					logger::warn("scene start (thread {}): script {} can't play with these actors ({}); the scene runs without it", a_id, g_script, pick.why);
					ReportFailedStart(g_script, g_scriptRun, questRun);
					if (joinStart && !swapStart) Notify("The next story can't play with these positions.");
					SelectStory({});
				} else {
					if (pick.id != g_script) logger::info("scene start (thread {}): story {} plays its version {}", a_id, g_script, pick.id);
					g_script = pick.id;
					PublishScript();
					g_roles = FormIds(pick.roles);
				}
			} else if (!g_script.empty()) {
				g_roles = FormIds(Scripts::Roles(g_script, actors));   // a dev test: bound on OStim's order
			}
			if (watch && !g_script.empty() && (!GetSettings().enabled || !View::Ready())) {
				logger::info("watch start (thread {}): the overlay is {}", a_id, GetSettings().enabled ? "unavailable" : "disabled");
				ReportFailedStart(g_script, g_scriptRun, questRun);
				SelectStory({});
			}
			if (!g_script.empty() && !questRun.empty() && Quests::BindRun(questRun, epoch, g_script, ActorHandles(actors)))
				g_scriptRun = questRun;
			if (joinStart) {
				if (g_script.empty()) Summon::FinishJoined(request, false);
				else Summon::BindJoined(request, g_scriptRun);
			}
			if (g_script.empty() && g_thread && !retiredRequest && !watch && !joinStart) {
				const auto pick = Scripts::AutoFor(sceneNow, actors);
				SelectStory(pick.id);
				g_roles = FormIds(pick.roles);
			}
			if (watch && g_script.empty()) {
				// no story for this NPC thread: nothing to watch. OStim VN's long timer would keep it for hours: stop it
				logger::warn("watch start (thread {}): no story plays; the NPC scene is stopped", a_id);
				g_active = false;
				ClearWatch();
				if (g_scene) g_scene->StopScene(kPlugin, a_id);
				return;
			}
			g_offers = g_script.empty() ? Scripts::Offers(Actors()) : json::array();
			if (!g_script.empty()) {
				const auto opening = Scripts::StartScene(g_script);
				if (const auto plugin = MissingPropPlugin(opening); !plugin.empty())
					logger::warn("script {}: opening scene {} needs prop plugin {}, which is not loaded; its prop may be invisible",
						g_script, opening, plugin);
			}
			logger::info("scene start (thread {}, {}){}{}{}", a_id, sceneNow, g_owned ? "" : " - not OStim VN's (Show=all)",
				g_test.empty() ? "" : " - test " + g_test, g_script.empty() ? "" : " - script " + g_script);
			if (!GetSettings().enabled) {
				logger::info("OStimVN.ini Enabled = 0: overlay stays hidden");
				return;
			}
			if (watch) {
				// The watch guards this thread while the player reads. Stall natural climaxes until the watcher leaves.
				Climax::SetWatchThread(a_id);
				if (!actors.empty()) g_watchCenter = actors.front()->GetPosition();
				json stall = json::array();
				for (const auto a : actors) stall.push_back({ { "formId", a->GetFormID() }, { "act", "stall" } });
				std::string err;
				if (!ActorOps(stall, err)) logger::warn("watch start (thread {}): holding the climax: {}", a_id, err);
			}
			View::Show("scene start");
			View::Send(json{ { "type", "start" }, { "data", State() } }.dump());
			g_lastSent = State().dump();
			Poll(epoch);
			Warmth::Begin();
			if (const auto sid = g_thread->GetCurrentSceneID(a_id)) Camera::PoseChanged(a_id, sid);
			// the camera a player's scene gets: Cinematic OStim Camera, or OStim's own scene mode. A seated watch starts its
			// camera once the seat runs (or the player stands)
			if (watch && !SeatBegin(a_id)) Camera::WatchBegin(a_id);
			else if (joinStart) {
				RE::Actor* partner = nullptr;
				for (const auto a : actors)
					if (a != RE::PlayerCharacter::GetSingleton()) { partner = a; break; }
				Camera::AfterJoin(partner);   // the cinematic camera that filmed the watch films the player's scene too
				Framing::Joined();
			}
			if (swapStart) SwapBound(a_id);   // step 4's ack: the leaver's seat and the restores follow
		}

		void FinishStory(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat, bool a_completed, bool a_failed, bool a_joining)
		{
			Bystanders::Release();
			g_equips.Clear();   // the story's equip objects are no longer put back after a migration
			const auto run = std::exchange(g_playingRun, {});
			const auto cast = std::exchange(g_playingCast, {});
			{
				// SkyrimNet (optional): the cast remembers what happened. Before the roles and the cast are cleared.
				SkyrimNet::Ending end{ a_script, run, a_completed ? a_beat : std::string(), a_epoch, a_completed, a_failed, {}, {} };
				for (const auto& h : cast)
					if (const auto a = h.get()) end.cast.push_back(a.get());
				for (const auto& [r, f] : g_roles) end.roles[r] = RE::TESForm::LookupByID<RE::Actor>(f);
				SkyrimNet::StoryFinished(end);
			}
			if (a_completed && g_test.empty() && !g_watch) g_replayCast = cast;   // no Replay for a watched NPC scene
			Quests::ReleaseStoryEscort(cast);
			if (g_scriptRun == run) g_scriptRun.clear();
			Scripts::SendRunEnd(a_script, run, a_completed ? 1.0f : 0.0f);
			Quests::EndRun(a_epoch, run, a_script, a_beat, a_completed, a_joining);
			if (!a_joining) Summon::FinishJoined(run, a_completed);
		}
	}

	namespace
	{
		void OnEnd(std::uint32_t a_id, std::uint64_t a_boundary)
		{
			if (a_boundary != g_climaxThread + 2) return;
			++g_startSeq;   // a start whose metadata hasn't come back yet is over
			if (g_threadId.load() != a_id || !g_active.exchange(false)) return;
			SwapSceneEnded();   // a swap's story: the leaver gets up from the seat too
			Bystanders::Release();
			QuestMarkers::SetCast({});
			RestoreHeadGearAfterEnd();   // what OStim VN took off the head itself goes back on after OStim's own redress
			ChainClear();
			const auto closingEpoch = g_epoch.load();
			ReplayEvent(g_script, closingEpoch, "end", {}, false);   // a replay the page didn't end (OStim ended the thread)
			if (const auto script = g_storyLifetime.EndFromThread(closingEpoch); !script.empty())
				FinishStory(script, closingEpoch, {}, false);
			// A quest can own this scene even if the page never started its story.
			Quests::AbortBoundRun(closingEpoch);
			Summon::FinishJoined(g_scriptRun, false);
			++g_epoch;
			Camera::ReleaseSceneEnd(true);   // an end while a migration held COC's end events: COC is told
			Camera::SceneEnd();
			Warmth::End();
			if (!g_watch) {
				const auto endedEpoch = g_epoch.load();
				Camera::AfterPlayerSceneEnd([endedEpoch]() { return g_epoch.load() == endedEpoch && !g_active.load(); });
				EndPlacement::AfterScene(Framing::LastPartners(), [endedEpoch]() { return g_epoch.load() == endedEpoch && !g_active.load(); });
			}
			logger::info("scene end (thread {})", a_id);
			g_test.clear();
			SelectStory({});
			g_roles.clear();
			g_owned = false;
			g_offers = json::array();
			View::Send(R"({"type":"end","data":{}})");
			// the mouse goes back to the game at once; the page stays up a few seconds so the end lines can be read,
			// unless the next scene has started by then (the epoch moved)
			View::SetCursor(false, "scene end");
			const auto epoch = g_epoch.load();
			std::thread([epoch]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(kEndLingerMs));
				SKSE::GetTaskInterface()->AddTask([epoch]() {
					if (g_epoch.load() == epoch && !g_active.load()) View::Hide("scene end");
				});
			}).detach();
		}

		class WatchSink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
			{
				// OStim's mod events fire for every thread (the C++ ModAPI callbacks only for the player's): queue, call nothing back
				if (!a_event) return RE::BSEventNotifyControl::kContinue;
				const auto thread = static_cast<std::uint32_t>(a_event->numArg);
				const auto epoch = g_epoch.load();
				const auto watched = g_watchThread.load();
				if (!watched || thread != watched) return RE::BSEventNotifyControl::kContinue;
				const bool node = a_event->eventName == "ostim_thread_scenechanged";
				const bool end = a_event->eventName == "ostim_thread_end";
				if (!node && !end) return RE::BSEventNotifyControl::kContinue;
				SKSE::GetTaskInterface()->AddTask([node, thread, epoch, scene = node ? Str(a_event->strArg.c_str()) : std::string()]() {
					if (g_swapping || SwapBusy() || !g_watch || g_watchThread.load() != thread || g_epoch.load() != epoch || !g_active.load()) return;
					if (node) {
						++g_watchNodeRevision;
						WatchNode(scene);
					} else {
						WatchThreadEnded("the NPC scene ended");
					}
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		// A load door activated by the player while the player's story scene runs (D-L1). The player's controls are off in
		// a scene, so this is another mod, a script or a test tool. OStim keeps a player thread across a cell change and
		// runs its actor tasks (lock, unlock: TranslateTo / StopTranslation) on the partner left in the old cell: after the
		// load the game's main thread hung for good, or crashed in StopTranslation when the thread was stopped during the
		// load. OStim stops a thread only from its own loop, which pauses with the load screen, so the stop can't finish
		// before the load: the door is refused instead, with a reason, and the scene goes on.
		struct DoorActivate
		{
			static inline REL::Relocation<bool(RE::TESObjectDOOR*, RE::TESObjectREFR*, RE::TESObjectREFR*,
				std::uint8_t, RE::TESBoundObject*, std::int32_t)> original;

			static bool Thunk(RE::TESObjectDOOR* a_door, RE::TESObjectREFR* a_target, RE::TESObjectREFR* a_activator,
				std::uint8_t a_activation, RE::TESBoundObject* a_object, std::int32_t a_count)
			{
				if (a_target && a_activator && a_activator->IsPlayerRef() && g_active.load() && !g_watch && !Stopping() &&
					a_target->extraList.GetTeleportLinkedDoor()) {
					logger::warn("scene (thread {}): the player activated load door {:08X} during the scene: refused (end the scene first)",
						g_threadId.load(), a_target->GetFormID());
					Notify("You can't leave in the middle of the scene. End it first.");
					return false;
				}
				return original(a_door, a_target, a_activator, a_activation, a_object, a_count);
			}
		};

		void OnThreadEvent(TA::ThreadEvent a_type, std::uint32_t a_id, void*)
		{
			// OStim's callback mutex is held here: queue the work, call nothing back into OStim
			const auto climaxThread = a_type == TA::ThreadEvent::ThreadStarted || a_type == TA::ThreadEvent::ThreadEnded
				? Climax::ThreadBoundary() : 0;
			SKSE::GetTaskInterface()->AddTask([a_type, a_id, climaxThread]() {
				if (g_swapping && !g_watch && a_id == g_threadId.load()) {
					if (climaxThread) g_climaxThread = climaxThread;
					return;
				}
				switch (a_type) {
				case TA::ThreadEvent::ThreadStarted: OnStart(a_id, climaxThread); break;
				case TA::ThreadEvent::ThreadEnded:
					if (SeatEnded(a_id, climaxThread)) break;   // a seated watch's seat: not a player scene of its own
					// OStim restores its saved camera settings before notifying ThreadEnded. That snapshot can contain
					// the watch's values. An unrelated player scene may have no overlay, so restore outside OnEnd's guards.
					if (g_thread && a_id == g_thread->GetPlayerThreadID()) {
						Camera::RestoreAfterPlayerScene([a_id, climaxThread]() {
							return Climax::CurrentThread(climaxThread) && !g_thread->IsThreadValid(a_id);
						});
					}
					OnEnd(a_id, climaxThread);
					break;
				case TA::ThreadEvent::NodeChanged:
					if (SeatNode(a_id)) break;   // the seat's scene: the page's seat row, never the watch's chain
					if (g_active.load()) {
						if (View::Shown()) View::Send(json{ { "type", "node" }, { "data", State() } }.dump());
						g_lastSent = State().dump();
						ChainOnNode();
						if (const auto sid = g_thread->GetCurrentSceneID(a_id)) Camera::PoseChanged(a_id, sid);
					}
					break;
				default: break;
				}
			});
		}
	}

	namespace detail
	{
		bool Ready(std::string& a_err)
		{
			if (!g_thread) {
				a_err = "OStim API not available";
				return false;
			}
			if (g_watchReading || !g_active.load()) {
				a_err = "no OStim scene is running";
				return false;
			}
			if (Stopping()) {
				a_err = "the OStim scene is ending";
				return false;
			}
			if (!g_thread->IsThreadValid(g_threadId.load())) {
				a_err = "no OStim scene is running";
				return false;
			}
			return true;
		}
	}

	void Init()
	{
		const auto ostim = GetModuleHandleW(L"OStim.dll");
		if (!ostim) {
			logger::error("OStim.dll is not loaded; OStim VN does nothing");
			return;
		}
		const auto reqThread = reinterpret_cast<TA::RequestFn>(reinterpret_cast<void*>(GetProcAddress(ostim, "RequestPluginAPI_Thread")));
		const auto reqScene = reinterpret_cast<SA::RequestFn>(reinterpret_cast<void*>(GetProcAddress(ostim, "RequestPluginAPI_Scene")));
		const REL::Version ver(0, 1, 0, 0);
		g_thread = reqThread ? reqThread(TA::InterfaceVersion::V1, kPlugin, ver) : nullptr;
		g_scene = reqScene ? reqScene(SA::InterfaceVersion::V1, kPlugin, ver) : nullptr;
		logger::info("OStim API: thread {} scene {}", g_thread ? "ok" : "MISSING", g_scene ? "ok" : "MISSING");
		if (!g_thread) {
			logger::error("OStim thread API missing (OStim Standalone 7.4a+ is needed); OStim VN does nothing");
			return;
		}
		Climax::Install(ostim);   // kPostLoad, before OStim starts threads
		ToyGuard::Install(ostim);   // kPostLoad, before OStim builds its ToyTable (kPostPostLoad)
		g_thread->RegisterEventCallback(&OnThreadEvent, nullptr);
		static WatchSink watchSink;
		if (const auto src = SKSE::GetModCallbackEventSource()) src->AddEventSink(&watchSink);
		REL::Relocation<std::uintptr_t> doorVtable{ RE::TESObjectDOOR::VTABLE[0] };
		DoorActivate::original = doorVtable.write_vfunc(0x37, DoorActivate::Thunk);   // TESObjectDOOR::Activate
		logger::info("OStim thread events registered");
		// OStim's plugin interface: its own check whether actors in an order fulfil a scene (Scripts' start order)
		namespace PI = OStimAPI::Plugin;
		const auto reqMap = reinterpret_cast<PI::RequestMapFn>(reinterpret_cast<void*>(GetProcAddress(ostim, "requestInterfaceMap")));
		const auto map = reqMap ? reqMap() : nullptr;
		const auto threads = map ? static_cast<PI::ThreadInterface*>(map->queryInterface(PI::ThreadInterface::NAME)) : nullptr;
		const auto version = threads ? threads->getVersion() : 0u;
		g_threads = version >= PI::kSafeStartVersion ? threads : nullptr;
		logger::info("OStim plugin interface Threads: {} (version {:08X}); start scenes are {}checked with OStim's own actor conditions", threads ? "ok" : "missing",
			version, g_threads ? "" : "NOT ");
	}

	bool Available() { return g_thread != nullptr; }
	bool Active() { return g_active.load(); }
	std::uint64_t Epoch() { return g_epoch.load(); }

	json State()
	{
		if (g_watchReading || (g_watch && g_watchFinale.is_object() && g_thread && !g_thread->IsThreadValid(g_threadId.load()))) {
			auto state = g_watchFinale;
			state["cursor"] = View::CursorOn();
			return state;
		}
		json s = json::object();
		s["active"] = g_active.load();
		s["cursor"] = View::CursorOn();
		s["player"] = PlayerInfo();
		s["ostim"] = g_thread != nullptr;
		s["canAuto"] = g_scene != nullptr;
		s["test"] = g_test;
		s["script"] = g_script;   // the version that plays (docs/versions.md)
		s["sceneEpoch"] = g_epoch.load();
		s["replaying"] = g_replaying;
		// the cast bound to the actors, role -> FormID (once, when the story was picked: a role keeps its actor in any slot)
		s["roles"] = json::object();
		for (const auto& [r, f] : g_roles) s["roles"][r] = f;
		s["story"] = g_script.empty() ? std::string() : Scripts::Story(g_script);
		s["owned"] = g_owned;
		s["watch"] = g_watch;
		s["offers"] = g_offers;
		s["web"] = Web::Base();   // the local web server: the page reads portraits from it
		// the game's language (Skyrim.ini sLanguage, e.g. "ENGLISH", "RUSSIAN"): the page's "Auto" dialogue language
		if (const auto lang = RE::GetINISetting("sLanguage:General"); lang && lang->GetType() == RE::Setting::Type::kString && lang->GetString()) {
			s["lang"] = std::string(lang->GetString());
		}
		if (!g_thread || !g_active.load()) return s;
		if (g_swapping || Stopping()) {
			// OStim's loop thread may be deleting the thread right now: the last state we read, no calls into OStim
			s.update(g_lastOStim);
			s["stopping"] = true;
			return s;
		}
		const auto id = g_threadId.load();
		if (!g_thread->IsThreadValid(id)) {
			s["active"] = false;
			return s;
		}
		const auto before = s;
		s["thread"] = id;
		const auto scene = CurrentScene(id);
		s["sceneId"] = scene;
		s["name"] = Str(g_thread->GetCurrentNodeName(id));
		s["speed"] = g_thread->GetCurrentSpeed(id);
		s["maxSpeed"] = g_thread->GetMaxSpeed(id);
		s["auto"] = g_thread->IsAutoMode(id);
		s["transition"] = g_watch ? Scenes::IsTransition(scene) : g_thread->IsTransition(id);
		s["sequence"] = g_thread->IsInSequence(id);
		s["locked"] = g_thread->IsPlayerControlDisabled(id);

		TA::ActorData actors[8]{};
		const auto    na = g_thread->GetActors(id, actors, 8);
		json          ja = json::array();
		for (std::uint32_t i = 0; i < na; ++i) {
			const auto& a = actors[i];
			const auto actor = RE::TESForm::LookupByID<RE::Actor>(a.formID);
			ja.push_back({ { "formId", a.formID }, { "id", Characters::IdOf(actor) }, { "name", ActorName(a.formID) }, { "female", a.isFemale },
				{ "excitement", static_cast<int>(a.excitement + 0.5f) }, { "climaxes", a.timesClimaxed },
				{ "player", RE::PlayerCharacter::GetSingleton() && a.formID == RE::PlayerCharacter::GetSingleton()->GetFormID() } });
		}
		s["actors"] = std::move(ja);
		if (ReviewNotesEnabled()) {
			if (const auto pc = RE::PlayerCharacter::GetSingleton()) {
				if (const auto loc = pc->GetCurrentLocation()) s["place"] = Str(loc->GetName());
				if (const auto cell = pc->GetParentCell()) s["cell"] = { { "name", Str(cell->GetName()) }, { "formId", cell->GetFormID() } };
			}
		}

		if (g_watch) {
			// an NPC thread has no player UI: the moves come from OStim VN's own scene index
			s["options"] = Scenes::Moves(scene);
			s["camera"] = Camera::WatchState();
			s["seat"] = SeatJson();
		} else {
			TA::NavigationData nav[64]{};
			const auto         nn = g_thread->GetNavigationOptions(id, nav, 64);
			json               jn = json::array();
			for (std::uint32_t i = 0; i < nn; ++i) {
				jn.push_back({ { "sceneId", Str(nav[i].sceneId) }, { "dest", Str(nav[i].destinationId) },
					{ "label", Str(nav[i].description) }, { "transition", nav[i].isTransition } });
			}
			s["options"] = std::move(jn);
			// the camera selector: the cinematic view or an actor's eyes (Pov.cpp)
			s["views"] = Pov::Options(Actors());
			s["view"] = Pov::Current();
			NpcSeatState(s);   // a swap's story: the leaver on the seat (state.seat, and in state.actors marked seat)
		}
		g_lastOStim = json::object();
		for (const auto& [k, v] : s.items())
			if (!before.contains(k)) g_lastOStim[k] = v;
		return s;
	}

	void Push(const char* a_why, bool a_force)
	{
		if (!View::Shown()) return;
		auto       s = State();
		const auto text = s.dump();
		if (!a_force && text == g_lastSent) return;
		g_lastSent = text;
		View::Send(json{ { "type", "state" }, { "data", std::move(s) } }.dump());
		logger::debug("state pushed ({})", a_why);
	}

	void Positions(const json& a_ids, std::uint64_t a_epoch, const std::string& a_beat, std::function<void(bool)> a_done)
	{
		const auto old = g_threadId.load();
		const auto refuse = [old, a_beat, a_done](const std::string& why) {
			logger::warn("positions: beat {} on thread {}: {}; continuing without swap", a_beat, old, why);
			a_done(false);
		};
		std::string err;
		if (g_swapping || a_epoch != Epoch() || PlayingScript().empty() || !Ready(err))
			return refuse(err.empty() ? "story changed or busy" : err);

		const auto actors = Actors();
		std::vector<RE::FormID> ids;
		if (!a_ids.is_array() || a_ids.size() != actors.size() || actors.empty()) return refuse("wrong actor count");
		bool same = true;
		for (const auto& value : a_ids) {
			const auto id = value.is_number_unsigned() ? value.get<RE::FormID>() : 0;
			const auto slot = g_thread->GetActorPosition(old, id);
			if (slot < 0 || std::find(ids.begin(), ids.end(), id) != ids.end()) return refuse("missing or duplicate actor");
			if (static_cast<std::size_t>(slot) != ids.size()) same = false;
			ids.push_back(id);
		}
		if (same) return a_done(true);
		const auto count = static_cast<std::uint32_t>(ids.size());
		if (!g_thread->HasCompatibleNode(old, ids.data(), count)) return refuse("no compatible node");

		// OStim NG can't reorder a running thread's actors: MigrateThread stops it and starts a new one with the same node,
		// furniture and speed. Cinematic OStim Camera is kept filming across it (Camera::HoldSceneEnd); the player's thread
		// only, a watch has its own camera path. releaseEnd gives COC its end events back once OStim is done.
		const bool player = !g_watch;
		const auto releaseEnd = [old](std::int32_t a_next) {
			// the scene is gone when no thread came out of it and the old one is closed (OStim closed it, then failed)
			Camera::ReleaseSceneEnd(a_next < 0 && !g_thread->IsThreadValid(old));
		};
		const auto migrate = [=](bool) {
			std::string why;
			if (g_swapping || a_epoch != Epoch() || PlayingScript().empty() || !Ready(why)) {
				if (player) releaseEnd(-1);
				return refuse(why.empty() ? "story changed or busy" : why);
			}
			const auto speed = g_thread->GetCurrentSpeed(old);
			using Completion = std::function<void(std::int32_t)>;
			auto* ctx = new Completion([=](std::int32_t next) {
				g_rebuildThread = -1;
				if (player) releaseEnd(next);
				if (!g_swapping || a_epoch != Epoch()) return;
				g_swapping = false;
				if (next < 0) return refuse("OStim migration failed");
				g_threadId = static_cast<std::uint32_t>(next);
				g_playingCast = ActorHandles(Actors());
				if (g_watch) {
					g_watchThread = g_threadId.load();
					Climax::SetWatchThread(g_threadId.load());
				} else {
					Climax::StoryPlaying(g_climaxThread, true);
				}
				std::string slots;
				for (const auto id : ids)
					slots += fmt::format(" {:08X}={}", id, g_thread->GetActorPosition(g_threadId.load(), id));
				logger::info("positions: beat {} migrated thread {} -> {}, GetActorPosition:{}", a_beat, old, next, slots);
				std::string error;
				if (g_thread->GetCurrentSpeed(g_threadId.load()) != speed) SetSpeed(speed, error);
				auto clothes = json::array();
				for (const auto& [actor, masks] : g_partialClothes) {
					if (masks.on) clothes.push_back({ { "formId", actor }, { "dress", true }, { "mask", masks.on } });
					if (masks.off) clothes.push_back({ { "formId", actor }, { "dress", false }, { "mask", masks.off } });
				}
				if (!clothes.empty() && !Clothes(clothes, error)) logger::warn("positions: restoring clothes: {}", error);
				auto ops = json::array();
				for (const auto& entry : g_overrides) ops.push_back(entry.second);
				if (!ops.empty() && !ActorOps(ops, error)) logger::warn("positions: restoring actors: {}", error);
				// OStim took the old thread's equip objects off: the story's go back on the same actors (by FormID; the
				// slots were just reordered). Equipping what is already on does nothing in OStim, so a beat that equips
				// the same item again keeps one.
				auto equips = json::array();
				for (const auto& [actor, type] : g_equips.Items())
					equips.push_back({ { "formId", actor }, { "act", "equip" }, { "value", type } });
				if (!equips.empty() && !ActorOps(equips, error)) logger::warn("positions: restoring equip objects: {}", error);
				logger::info("migration: re-applied {} equip(s)", equips.size());
				Push("positions", true);
				a_done(true);
			});
			g_swapping = true;
			g_rebuildSinceMs = NowMs();
			g_rebuildThread = static_cast<std::int32_t>(old);   // OStimVN.ThreadState: the story still plays while OStim rebuilds it
			// OStim calls back even on synchronous refusal, possibly under its thread lock.
			g_thread->MigrateThread(old, ids.data(), count, [](std::int32_t next, void* context) {
				const std::unique_ptr<Completion> finish(static_cast<Completion*>(context));
				SKSE::GetTaskInterface()->AddTask([next, done = std::move(*finish)]() { done(next); });
			}, ctx, 500);
		};
		if (player) Camera::HoldSceneEnd(migrate);
		else migrate(false);
	}

	bool Navigate(const std::string& a_sceneId, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		const auto r = g_thread->NavigateToScene(g_threadId.load(), a_sceneId.c_str());
		if (r != TA::APIResult::OK) {
			a_err = "OStim refused the scene change";
			return false;
		}
		logger::info("navigate -> {}", a_sceneId);
		return true;
	}

	bool SetSpeed(std::int32_t a_speed, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		const auto id = g_threadId.load();
		const auto speed = std::clamp(a_speed, 0, std::max(0, g_thread->GetMaxSpeed(id)));
		if (g_thread->SetSpeed(id, speed) != TA::APIResult::OK) {
			a_err = "OStim refused the speed";
			return false;
		}
		logger::info("speed -> {}", speed);
		return true;
	}

	// A beat's sequence: OThread.PlaySequence (navigate to its first scene when OStim can, else warp there). OStim does
	// nothing when it has no such sequence or the actors don't fit it; the page sees state.sequence stay false.
	bool PlaySequence(const std::string& a_id, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		if (a_id.empty()) {
			a_err = "sequence: no id";
			return false;
		}
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			a_err = "no Papyrus VM";
			return false;
		}
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
		auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(g_threadId.load()), RE::BSFixedString(a_id), bool{ true }, bool{ false });
		if (!vm->DispatchStaticCall("OThread", "PlaySequence", args, none)) {
			a_err = "OThread.PlaySequence could not be called";
			return false;
		}
		logger::info("sequence -> {}", a_id);
		return true;
	}

	bool StopSequence(std::function<void()> a_done, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		const auto id = g_threadId.load();
		const auto scene = CurrentScene(id);
		if (scene.empty()) {
			a_err = "stopSequence: no current OStim scene";
			return false;
		}
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			a_err = "no Papyrus VM";
			return false;
		}
		// WarpTo clears OStim's node queue even when the scene stays the same.
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new SequenceStopCallback(g_epoch.load(), std::move(a_done)) };
		auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(id), RE::BSFixedString(scene), bool{ false });
		if (!vm->DispatchStaticCall("OThread", "WarpTo", args, cb)) {
			a_err = "OThread.WarpTo could not be called";
			return false;
		}
		logger::info("stop sequence -> {}", scene);
		return true;
	}

	bool SetAuto(bool a_on, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		if (!g_scene) {
			a_err = "OStim scene API missing";
			return false;
		}
		if (g_scene->SetAutoMode(kPlugin, g_threadId.load(), a_on) != SA::APIResult::OK) {
			a_err = "OStim refused auto mode";
			return false;
		}
		logger::info("OStim auto mode -> {}", a_on);
		return true;
	}

	bool Stop(std::string& a_err)
	{
		if (Watching() && (g_watchReading || (g_thread && !Stopping() && !g_thread->IsThreadValid(g_threadId.load())))) {
			TeardownWatch("the watcher finished reading", !g_watchEndBeat.empty(), false);   // a non-end beat: OStim ended it early
			return true;
		}
		if (g_active.load() && Stopping()) return true;   // asked already; OStim is closing it
		if (!Ready(a_err)) return false;
		if (!g_scene) {
			a_err = "OStim scene API missing";
			return false;
		}
		if (g_scene->StopScene(kPlugin, g_threadId.load()) != SA::APIResult::OK) {
			a_err = "OStim refused to stop";
			return false;
		}
		if (g_watch) g_watchFinale = nullptr;
		g_stopAtMs = NowMs();
		g_stopEpoch = g_epoch.load();
		logger::info("stop requested");
		return true;
	}

	bool IntendedSexOnly() { return g_thread && g_thread->IsIntendedSexOnly(); }
	bool UnrestrictedNavigation() { return g_thread && g_thread->IsUnrestrictedNavigation(); }

	std::string SceneSpelling(const std::string& a_sceneId)
	{
		if (!g_thread || a_sceneId.empty()) return {};
		TA::SceneSearchResult info{};
		return g_thread->GetSceneInfo(a_sceneId.c_str(), &info) && info.sceneId ? Str(info.sceneId) : std::string();
	}

	std::optional<bool> FulfilsStart(const std::vector<RE::Actor*>& a_actors, const std::string& a_sceneId)
	{
		// OStim's getNodeById on an unknown id gives null and setStartingNodeSafe would read it: known scenes only
		if (!g_threads || a_actors.empty() || SceneSpelling(a_sceneId).empty()) return std::nullopt;
		std::vector<void*> list(a_actors.begin(), a_actors.end());
		const auto b = g_threads->createThreadBuilder(static_cast<std::uint32_t>(list.size()), list.data());
		if (!b) return std::nullopt;   // an actor is not eligible: OStim's Create refuses it, and the start says so
		const bool ok = b->setStartingNodeSafe(a_sceneId.c_str());
		b->cancel();   // deletes the builder (OStim's own allocation)
		return ok;
	}

	bool SceneExists(const std::string& a_sceneId)
	{
		if (!g_thread || a_sceneId.empty()) return true;
		TA::SceneSearchResult info{};
		return g_thread->GetSceneInfo(a_sceneId.c_str(), &info);
	}

	std::string SceneName(const std::string& a_sceneId)
	{
		// OStim's scene table is built at load and only read afterwards, so the web thread may look a name up
		if (!g_thread || a_sceneId.empty()) return {};
		TA::SceneSearchResult info{};
		return g_thread->GetSceneInfo(a_sceneId.c_str(), &info) ? Str(info.name) : std::string();
	}

	bool InAnyThread(RE::Actor* a_actor) { return g_thread && a_actor && g_thread->IsActorInAnyThread(a_actor->GetFormID()); }

	bool PlayerThreadRunning() { return g_active.load() || (g_thread && g_thread->IsThreadValid(g_thread->GetPlayerThreadID())); }

	std::vector<RE::Actor*> Actors()
	{
		std::vector<RE::Actor*> out;
		if (!g_thread || !g_active.load() || Stopping()) return out;
		TA::ActorData actors[8]{};
		const auto    n = g_thread->GetActors(g_threadId.load(), actors, 8);
		for (std::uint32_t i = 0; i < n; ++i)
			if (const auto a = RE::TESForm::LookupByID<RE::Actor>(actors[i].formID)) out.push_back(a);
		return out;
	}

	std::string CurrentSceneId() { return g_watch ? std::string() : CurrentScene(g_threadId.load()); }

	std::string CurrentScript()
	{
		std::scoped_lock l(g_scriptLock);
		return g_scriptShared;
	}

	std::string PlayingScript()
	{
		if (!g_active.load() || !Climax::CurrentThread(g_climaxThread)) return {};
		if (g_replaying) return g_script;
		const auto script = g_storyLifetime.Playing(g_epoch.load());
		return script == g_script ? script : std::string();
	}

	void StoryStarted(const std::string& a_script, std::uint64_t a_epoch)
	{
		if (!g_active.load() || g_epoch.load() != a_epoch || g_script.empty() || g_script != a_script) return;
		if (g_storyLifetime.Begin(a_epoch, a_script, [] { return Climax::StoryPlaying(g_climaxThread, true); })) {
			g_playingRun = g_scriptRun;
			g_playingCast = ActorHandles(Actors());
			// Keep the cast through the closing animation, a chain, or a replay in the same thread.
			if (!g_watch) QuestMarkers::SetCast(g_playingCast);
			Quests::ReleaseStoryEscort(g_playingCast);
			Bystanders::Tick(a_script);
			Scripts::SendRunStart(a_script, g_playingRun);
		}
	}

	void StoryEnded(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat, bool a_completed, bool a_failed)
	{
		if (!g_active.load() || g_epoch.load() != a_epoch) return;
		if (g_storyLifetime.EndFromPage(a_epoch, a_script, [] { return Climax::StoryPlaying(g_climaxThread, false); })) {
			if (g_watch && !g_watchReading) g_watchFinale = nullptr;
			// a swap follows (SceneSwap.cpp): like a join, the start's summons go on to the next story
			const bool swapping = g_watch && a_completed && !a_failed && SwapCarriesSummons(a_script, a_epoch, a_beat);
			FinishStory(a_script, a_epoch, a_beat, a_completed, a_failed, swapping);
		} else return;
		if (a_failed && !a_completed && !g_owned) QuestMarkers::SetCast({});   // this thread stays open without the story
		if (EndThreadAfterFailure(a_failed, a_completed, g_owned)) {
			// the story cannot play here: end the thread we started (OnEnd closes the menu and releases everyone)
			std::string err;
			logger::warn("story {} failed: ending the OStim thread OStim VN started", a_script);
			if (!Stop(err)) logger::warn("story {} failed: the thread could not be ended: {}", a_script, err);
		}
	}

	void OnPreLoad()
	{
		QuestMarkers::SetCast({});
		RevertWatchPoses();
		SeatReset();
		SwapReset();
		Camera::WatchEnd("load");
		Camera::RestoreHandedOffSettings();
		ClearWatch();
		g_join = {};
		g_swapping = false;
		g_overrides.clear();
		g_partialClothes.clear();
		g_equips.Clear();
		Scripts::CaptureDroppedRun(g_storyLifetime.Playing(g_epoch.load()), g_playingRun);
		Scripts::CaptureDroppedRun(g_script, g_scriptRun);
		PendingRequest dropped;
		{
			std::scoped_lock l(g_requestLock);
			dropped = std::exchange(g_request, {});
		}
		Scripts::CaptureDroppedRun(dropped.script, dropped.run);
		Scripts::CaptureDroppedRun(g_chain.story, g_chain.run);
		g_climaxThread = Climax::ThreadBoundary();
		Bystanders::Release();
		ForgetHeadGear();
		g_rebuildThread = -1;
		g_storyLifetime = {};
		g_playingRun.clear();
		g_playingCast.clear();
		ChainClear();
		Camera::ReleaseSceneEnd(false, true);
		Camera::SceneEnd();
		Warmth::End();
		g_test.clear();
		SelectStory({});
		g_roles.clear();
		g_owned = false;
		++g_startSeq;
		g_offers = json::array();
		if (View::Shown()) View::Send(R"({"type":"reset","data":{}})");   // the page drops its story without an end event
		if (g_active.exchange(false)) ++g_epoch;
		View::Hide("load");
	}
}
