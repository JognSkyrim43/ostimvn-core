// OSV::Scene: watch stories (docs/api.md section 12): an NPC-only thread the player watches, leaves or joins, and
// the actors' poses saved with the game.
#include "SceneInternal.h"
#include "Summon.h"

namespace OSV::Scene
{
	namespace detail
	{
		// ------------------------------------------------------------ watch stories (an NPC-only thread, the player watches)

		void ClearWatch()
		{
			Climax::SetWatchThread(0);
			g_watch = false;
			g_watchThread = 0;
			g_watchRun.clear();
			g_watchScene.clear();
			g_watchReadPending = false;
			g_watchEndBeat.clear();
			g_watchCell = 0;
			g_watchReading = false;
			g_watchClimaxAt.reset();
			g_watchFinale = nullptr;
			g_watchPoses.clear();
		}

		void Notify(const std::string& a_text)
		{
			if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
				const auto args = RE::MakeFunctionArguments(RE::BSFixedString(a_text));
				vm->DispatchStaticCall("Debug", "Notification", args, none);
			}
		}

		// Close the story and release its camera. a_release lets the NPC thread continue on its own.
		void TeardownWatch(const char* a_why, bool a_completed, bool a_release, bool a_linger)
		{
			if (!g_watch || !g_active.load()) return;
			const auto id = g_threadId.load();
			const bool seat = SeatTeardown(a_why);   // the player gets up first; thread 0 is then ours, not a player scene
			Climax::SetWatchThread(0);
			if (a_release && !g_watchReading && g_thread && g_thread->IsThreadValid(id)) {
				json permit = json::array();
				for (const auto a : Actors()) permit.push_back({ { "formId", a->GetFormID() }, { "act", "permit" } });
				std::string err;
				if (!ActorOps(permit, err)) logger::warn("watch end (thread {}): releasing the climax: {}", id, err);
				if (g_scene) g_scene->SetAutoMode(kPlugin, id, true);
			}
			ChainClear();
			const auto closingEpoch = g_epoch.load();
			const auto beat = g_watchEndBeat;
			if (const auto script = g_storyLifetime.EndFromThread(closingEpoch); !script.empty())
				FinishStory(script, closingEpoch, beat, a_completed);
			Quests::AbortBoundRun(closingEpoch);
			g_active = false;
			const bool playerScene = !seat && g_thread && g_thread->IsThreadValid(g_thread->GetPlayerThreadID());
			if (!playerScene) g_climaxThread = Climax::ThreadBoundary();   // preserve the player scene's generation on handoff
			++g_startSeq;
			++g_epoch;
			Camera::WatchEnd(a_why, playerScene ? Camera::WatchExit::PlayerScene : Camera::WatchExit::Restore);
			logger::info("watch end (thread {}): {}", id, a_why);
			ClearWatch();
			g_test.clear();
			SelectStory({});
			g_roles.clear();
			g_owned = false;
			g_offers = json::array();
			View::Send(json{ { "type", "end" }, { "data", { { "completed", a_completed } } } }.dump());
			View::SetCursor(false, "watch end");
			if (!a_linger) {
				View::Hide("watch end");
				return;
			}
			const auto epoch = g_epoch.load();
			std::thread([epoch]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(kEndLingerMs));
				SKSE::GetTaskInterface()->AddTask([epoch]() {
					if (g_epoch.load() == epoch && !g_active.load()) View::Hide("watch end");
				});
			}).detach();
		}

		void AbandonWatch(const char* a_why) { TeardownWatch(a_why, false, true, false); }
	}

	namespace
	{
		bool WatchCellChanged()
		{
			return g_watchCell && CellId(RE::PlayerCharacter::GetSingleton()) != g_watchCell;
		}

		void WatchLostSight(const char* a_why, bool a_release)
		{
			Notify("You've lost sight of them.");
			TeardownWatch(a_why, false, a_release, false);
		}
	}

	namespace detail
	{
		void WatchThreadEnded(const char* a_why)
		{
			const auto player = g_thread ? g_thread->GetPlayerThreadID() : 0u;
			if (g_thread && g_thread->IsThreadValid(player) && !SeatHolds(player)) return AbandonWatch("a scene of the player started");
			if (WatchCellChanged()) return WatchLostSight("the watcher left the cell", false);
			if (!g_watchEndBeat.empty() && g_watchFinale.is_object()) {
				g_watchReading = true;
				g_watchThread = 0;
				Camera::WatchEnd(a_why);
				logger::info("watch finale: the NPC scene ended; waiting for the last line to be read");
				Push("watch finale", true);
				return;
			}
			// A scripted climax before the end beat (an afterglow follows). OStim 7.5.2a's guard keeps the thread; any other
			// build applies its end-on-climax settings ~4 s later. Keep the beat readable; Next then ends the story, not completed.
			const auto sinceClimax = g_watchClimaxAt ? std::chrono::steady_clock::now() - *g_watchClimaxAt : std::chrono::steady_clock::duration::max();
			if (g_watchEndBeat.empty() && sinceClimax < std::chrono::seconds(kWatchClimaxEndS)) {
				const auto secs = std::chrono::duration_cast<std::chrono::milliseconds>(sinceClimax).count() / 1000.0;
				if (Climax::WatchSupported()) {
					logger::warn("watch: the NPC scene ended {:.1f} s after a scripted climax, before the story's end beat, although the climax guard is on ({}; another mod or OStim itself)", secs, a_why);
				} else if (auto state = json::parse(g_lastSent, nullptr, false); state.is_object()) {
					logger::warn("watch: OStim ended the NPC scene {:.1f} s after a scripted climax, before the story's end beat. This OStim.dll has no climax guard "
						"(beats after a climax in a watch story need OStim Standalone 7.5.2a), so OStim's end-on-climax settings apply. The beat stays readable; the story ends not completed", secs);
					state.update({ { "active", true }, { "finaleReading", true }, { "camera", "none" },
						{ "auto", false }, { "sequence", false }, { "speed", 0 }, { "maxSpeed", 0 } });
					g_watchFinale = std::move(state);
					g_watchReading = true;
					g_watchThread = 0;
					Camera::WatchEnd(a_why);
					Push("watch climax end", true);
					return;
				}
			}
			TeardownWatch(a_why, !g_watchEndBeat.empty(), false);
		}

		void WatchNode(std::string a_scene)
		{
			if (a_scene.empty() || a_scene == g_watchScene) return;
			g_watchScene = std::move(a_scene);
			const auto state = State();
			if (View::Shown()) View::Send(json{ { "type", "node" }, { "data", state } }.dump());
			g_lastSent = state.dump();
			ChainOnNode();
		}
	}

	namespace
	{
		void FailJoin(const std::string& a_run, const char* a_reason)
		{
			if (!g_join.on || g_join.run != a_run) return;
			const auto epoch = g_join.epoch;
			g_join = {};
			Summon::FinishJoined(a_run, false);
			ClearPendingScript(a_run);
			logger::warn("join: {}", a_reason);
			if (g_epoch.load() != epoch) return;

			const bool stillWatching = g_watch && g_watchRun == a_run && g_active.load();
			const bool canContinue = stillWatching && g_thread && g_thread->IsThreadValid(g_threadId.load());
			Notify(canContinue ? "You can't join this scene. They'll carry on." : "You can't join this scene.");
			if (stillWatching) {
				TeardownWatch("the join failed", true, canContinue, false);
				return;
			}
			if (!g_active.exchange(false)) return;
			++g_epoch;
			ChainClear();
			Quests::AbortBoundRun(epoch);
			Camera::WatchEnd("join failed");
			SelectStory({});
			g_test.clear();
			g_roles.clear();
			g_owned = false;
			g_offers = json::array();
			View::Send(R"({"type":"end","data":{}})");
			View::SetCursor(false, "join failed");
			View::Hide("join failed");
		}
	}

	namespace detail
	{
		// Recover missed node/end events and check the distance the player may watch from.
		void WatchTick()
		{
			if (WatchCellChanged()) return WatchLostSight("the watcher left the cell", true);
			const auto id = g_threadId.load();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const float limit = static_cast<float>(GetSettings().watchDistance);
			if (g_watchReading) {
				if (pc && pc->GetPosition().GetDistance(g_watchCenter) > limit) WatchLostSight("the watcher walked away", false);
				return;
			}
			if (!g_thread || !g_thread->IsThreadValid(id)) return WatchThreadEnded("the NPC scene is gone");
			SeatTick();
			if (!Watching()) return;
			if (!g_watchReadPending) {
				g_watchReadPending = true;
				const auto epoch = g_epoch.load();
				const auto revision = g_watchNodeRevision;
				ReadWatchScene(id, [epoch, revision](bool a_ok, std::string a_scene) {
					if (g_epoch.load() != epoch || !g_watch) return;
					g_watchReadPending = false;
					if (a_ok && g_watchNodeRevision == revision) WatchNode(std::move(a_scene));
				});
			}
			const auto actors = Actors();
			if (!pc || actors.empty()) return;
			g_watchCenter = actors.front()->GetPosition();
			const auto  here = pc->GetPosition();
			float       nearest = 1e12f;
			for (const auto a : actors) nearest = std::min(nearest, here.GetDistance(a->GetPosition()));
			if (nearest > limit) WatchLostSight("the watcher walked away", true);
		}
	}

	namespace
	{
		void FailWatchStart(std::uint32_t a_id, const std::string& a_run)
		{
			// taken only if still pending: a request SetPendingScript replaced meanwhile was reported by it
			PendingRequest req;
			{
				std::scoped_lock l(g_requestLock);
				if (!a_run.empty() && g_request.run == a_run) req = std::exchange(g_request, {});
			}
			if (!req.run.empty()) ReportFailedStart(req.script, a_run, req.questRun);
			if (g_scene && g_thread && g_thread->IsThreadValid(a_id)) g_scene->StopScene(kPlugin, a_id);
		}

		// OStim's NPC builder returns only after the thread has started. GetScene still needs a Papyrus round trip.
		void TryBindWatch(std::uint32_t a_id, const std::string& a_run, std::optional<std::string> a_scene = std::nullopt)
		{
			if (!g_thread) return;
			std::string pendingRun;
			RE::FormID  pendingCell = 0;
			{
				std::scoped_lock l(g_requestLock);
				pendingRun = g_request.run;
				pendingCell = g_request.watchCell;
			}
			if (a_run.empty() || a_run != pendingRun) {
				logger::warn("watch bind (thread {}): run '{}' is not pending; ignored", a_id, a_run);
				return;
			}
			if (g_watch || g_active.load() || g_thread->IsThreadValid(g_thread->GetPlayerThreadID())) {
				logger::warn("watch bind (thread {}): another scene is running; the NPC scene is stopped", a_id);
				return FailWatchStart(a_id, a_run);
			}
			if (!g_thread->IsThreadValid(a_id) || (pendingCell &&
				CellId(RE::PlayerCharacter::GetSingleton()) != pendingCell)) {
				logger::info("watch bind (thread {}): the NPC scene ended or the watcher left the cell during start", a_id);
				Notify("You've lost sight of them.");
				return FailWatchStart(a_id, a_run);
			}
			if (!a_scene) {
				if (g_scene) g_scene->SetAutoMode(kPlugin, a_id, false);
				ReadWatchScene(a_id, [a_id, a_run](bool a_ok, std::string a_node) {
					TryBindWatch(a_id, a_run, a_ok ? std::move(a_node) : std::string());
				});
				return;
			}
			if (a_scene->empty()) {
				logger::warn("watch bind (thread {}): OStim returned no scene", a_id);
				Notify("The watch scene couldn't start.");
				return FailWatchStart(a_id, a_run);
			}
			g_climaxThread = Climax::ThreadBoundary();
			++g_startSeq;
			Decide(a_id, true, { std::string(kMetaRun) + a_run }, std::move(*a_scene));
		}
	}

	void BindWatch(std::uint32_t a_thread, const std::string& a_run)
	{
		if (!a_thread) return;
		SKSE::GetTaskInterface()->AddTask([a_thread, a_run]() { TryBindWatch(a_thread, a_run); });
	}

	bool Watching() { return g_watch && g_active.load(); }

	void WatchEndBeat(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat)
	{
		if (!g_watch || !g_active.load() || g_epoch.load() != a_epoch || g_script != a_script) return;
		g_watchEndBeat = a_beat;
		if (a_beat.empty() && !g_watchReading) g_watchFinale = nullptr;
	}

	// the watcher walks away: the NPCs carry on without the story
	bool Leave(std::string& a_err)
	{
		if (!Watching()) {
			a_err = "no watch scene is running";
			return false;
		}
		TeardownWatch("the watcher left", !g_watchEndBeat.empty(), true);
		return true;
	}

	namespace
	{
		class JoinSortCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit JoinSortCallback(std::function<void(const RE::BSScript::Variable&)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([then = _then, result = std::move(a_result)]() { then(result); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(const RE::BSScript::Variable&)> _then;
		};

		// OStim sorts the same authored arrangement again during migration.
		void MigrateWatch(const std::string& a_beat, const std::vector<RE::FormID>& a_ids, const Scripts::Pick& a_pick)
		{
			const auto thread = g_threadId.load();
			const auto run = g_watchRun;
			// the next story waits for the player's thread to start (it carries the watch's run in its metadata)
			{
				PendingRequest req;
				req.script = a_pick.id;
				req.run = run;
				req.generation = LoadGeneration();
				req.roles = FormIds(a_pick.roles);
				req.actors = a_ids;   // no start scene: OStim picks the migrated thread's start node
				std::scoped_lock l(g_requestLock);
				g_request = std::move(req);
			}
			g_join = { true, run, g_epoch.load() };
			auto* ctx = new std::string(run);
			const auto done = [](std::int32_t a_new, void* a_ctx) {
				const std::unique_ptr<std::string> pendingRun(static_cast<std::string*>(a_ctx));
				if (a_new >= 0) return;
				SKSE::GetTaskInterface()->AddTask([run = std::move(*pendingRun)]() {
					FailJoin(run, "OStim could not migrate the watch thread");
				});
			};
			// the watch's story is over now: its camera hands over (the player's scene starts on the same camera mode)
			Camera::WatchEnd("join", Camera::WatchExit::Join);
			const auto ok = g_thread->MigrateThread(thread, a_ids.data(), static_cast<std::uint32_t>(a_ids.size()), done, ctx, 500);
			// OStim invokes the callback even on synchronous refusal. It owns ctx and handles failure on the game thread.
			if (ok < 0) return;
			logger::info("join: thread {} migrates with the player ({} actors) -> {}", thread, a_ids.size(), a_pick.id);
			// the old watch thread ends on its own: its events are ignored from here; the page shows the story that ended
			const auto closingEpoch = g_epoch.load();
			if (const auto script = g_storyLifetime.EndFromThread(closingEpoch); !script.empty())
				FinishStory(script, closingEpoch, a_beat, true, false, true);
			ClearWatch();
			std::thread([run]() {
				std::this_thread::sleep_for(std::chrono::seconds(15));
				SKSE::GetTaskInterface()->AddTask([run]() {
					FailJoin(run, "no player scene started within 15 s");
				});
			}).detach();
		}

		struct JoinPreflight
		{
			std::string story;
			std::string beat;
			std::uint64_t epoch;
			RE::FormID player;
			std::chrono::steady_clock::time_point deadline;
			std::vector<RE::FormID> watchActors;
			std::map<std::string, RE::Actor*> watchRoles;
			std::set<std::string> tried;
			std::string refusal;
			std::function<void(std::string)> reply;
		};

		RE::FormID ActorId(const RE::Actor* a_actor) { return a_actor->GetFormID(); }

		bool CanCheckJoin(const JoinPreflight& a_check, const std::vector<RE::Actor*>& a_actors)
		{
			if (g_epoch.load() != a_check.epoch || !Watching() || g_join.on ||
				!g_thread->IsThreadValid(g_threadId.load()) || g_watchEndBeat != a_check.beat) return false;
			if (std::chrono::steady_clock::now() >= a_check.deadline)
				a_check.reply("You can't join. OStim took too long to check the positions.");
			else if (!std::ranges::equal(a_actors, a_check.watchActors, {}, ActorId))
				a_check.reply("You can't join. The watch cast has changed.");
			else if (g_thread->IsActorInAnyThread(a_check.player))
				a_check.reply("You can't join while you're in another scene.");
			else return true;
			return false;
		}

		void TryJoinVersion(const std::shared_ptr<JoinPreflight>& a_check)
		{
			auto cast = Actors();
			if (!CanCheckJoin(*a_check, cast)) return;
			const auto player = RE::PlayerCharacter::GetSingleton();
			if (!player) {
				a_check->reply("You can't join. The player is unavailable.");
				return;
			}
			cast.push_back(player);
			auto arrangement = Scripts::ArrangeJoin(a_check->story, cast, a_check->watchRoles, a_check->tried);
			if (!arrangement.why.empty()) {
				const auto& reason = a_check->refusal.empty() ? arrangement.why : a_check->refusal;
				a_check->reply(reason == "sexes" ? "You can't join. OStim's positions don't fit the next story." :
					"You can't join. The next story is unavailable (" + reason + ").");
				return;
			}
			a_check->tried.insert(arrangement.id);
			std::vector<RE::FormID> ids;
			std::ranges::transform(arrangement.actors, std::back_inserter(ids), ActorId);

			// OActorUtil.Sort uses the same empty dominant list and player index as MigrateThread.
			const auto onSorted = [check = a_check, id = std::move(arrangement.id), roles = std::move(arrangement.roles),
				ids = std::move(ids)](const RE::BSScript::Variable& a_result) {
				if (!CanCheckJoin(*check, Actors())) return;
				const auto sorted = a_result.IsArray() ? a_result.Unpack<std::vector<RE::Actor*>>() : std::vector<RE::Actor*>();
				if (std::ranges::any_of(sorted, [](const RE::Actor* a_actor) { return !a_actor; }) ||
					!std::ranges::is_permutation(sorted, ids, {}, ActorId)) {
					check->reply("You can't join. OStim couldn't check the positions.");
					return;
				}
				const auto pick = Scripts::CheckJoinVersion(id, sorted, &roles);
				if (!pick.why.empty()) {
					check->refusal = pick.why;
					TryJoinVersion(check);   // arrange the next version before asking OStim to sort it
					return;
				}
				MigrateWatch(check->beat, ids, pick);
				check->reply({});
			};
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new JoinSortCallback(onSorted) };
			const auto args = RE::MakeFunctionArguments(std::move(arrangement.actors), std::vector<RE::Actor*>{}, -1);
			if (!vm || !vm->DispatchStaticCall("OActorUtil", "Sort", args, cb))
				a_check->reply("You can't join. OStim couldn't check the positions.");
		}
	}

	void Join(const std::string& a_script, const std::string& a_beat, std::function<void(std::string)> a_done)
	{
		if (g_watchReading) {
			Notify("The scene has already ended.");
			a_done("The scene has already ended.");
			return;
		}
		if (!Watching() || !g_thread || g_join.on || g_script != a_script) {
			a_done("This watch scene is no longer available to join.");
			return;
		}
		if (g_seat.phase != SeatPhase::None) {
			// a seated watch: the player gets up first (OStim stops the seat after its fade), then joins as from standing
			const auto epoch = g_epoch.load();
			SeatStand("join", [a_script, a_beat, epoch, done = std::move(a_done)](bool a_free) mutable {
				if (g_epoch.load() != epoch || !Watching()) return done("This watch scene is no longer available to join.");
				if (!a_free) {
					Notify("You can't get up from the seat.");
					return done("You can't get up from the seat.");
				}
				Join(a_script, a_beat, std::move(done));
			});
			return;
		}
		const auto reply = [done = std::move(a_done)](std::string a_err) {
			if (!a_err.empty()) Notify(a_err);
			done(std::move(a_err));
		};
		const auto sc = Scripts::Get(a_script);
		const auto beats = sc.is_object() && sc.contains("beats") && sc["beats"].is_object() ? sc["beats"] : json::object();
		const auto beatId = Scripts::CanonicalBeat(a_script, a_beat);
		const auto beat = beats.contains(beatId) ? beats[beatId] : json();
		const auto then = beat.is_object() && beat.contains("then") && beat["then"].is_object() ? beat["then"] : json();
		const auto story = then.is_object() ? then.value("story", std::string()) : std::string();
		if (beatId != g_watchEndBeat || story.empty() || !then.value("join", false)) {
			reply("You can't join from this beat.");
			return;
		}
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || InAnyThread(player)) {
			reply("You can't join while you're in another scene.");
			return;
		}
		auto check = std::make_shared<JoinPreflight>();
		check->story = story;
		check->beat = beatId;
		check->epoch = g_epoch.load();
		check->player = player->GetFormID();
		check->deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);   // the page waits 5 s for a reply
		check->reply = reply;
		const auto cast = Actors();
		std::ranges::transform(cast, std::back_inserter(check->watchActors), ActorId);
		for (const auto& [role, id] : g_roles)
			if (const auto actor = std::ranges::find(cast, id, ActorId); actor != cast.end()) check->watchRoles.emplace(role, *actor);
		TryJoinVersion(check);
	}

	void SaveWatchPoses(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type)
	{
		if (!Watching() || g_watchReading || g_watchPoses.empty() || !g_thread->IsThreadValid(g_threadId.load())) return;
		std::vector<WatchActorPose> poses;
		for (auto pose : g_watchPoses) {
			const auto actor = RE::TESForm::LookupByID<RE::Actor>(pose.actor);
			if (!actor || CellId(actor) != pose.cell) continue;
			pose.inScene = actor->GetPosition();
			poses.push_back(pose);
		}
		if (!poses.empty() && a_intfc->OpenRecord(a_type, 1)) {
			for (const auto& pose : poses) a_intfc->WriteRecordData(&pose, sizeof(pose));
		}
	}

	void LoadWatchPoses(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
	{
		if (a_version != 1 || a_length % sizeof(WatchActorPose) || a_length > 8 * sizeof(WatchActorPose)) return;
		for (std::size_t i = 0; i < a_length / sizeof(WatchActorPose); ++i) {
			WatchActorPose pose{};
			if (a_intfc->ReadRecordData(&pose, sizeof(pose)) != sizeof(pose)) return;
			if (a_intfc->ResolveFormID(pose.actor, pose.actor) && a_intfc->ResolveFormID(pose.cell, pose.cell))
				g_loadedWatchPoses.push_back(pose);
		}
	}

	void RevertWatchPoses() { g_loadedWatchPoses.clear(); }

	void RestoreWatchPoses()
	{
		const auto poses = std::exchange(g_loadedWatchPoses, {});
		if (poses.empty()) return;
		const auto seq = g_startSeq;
		SKSE::GetTaskInterface()->AddTask([poses, seq]() {
			// By the next game task, OStim has processed PostLoadGame and released the serialized actors.
			if (g_startSeq != seq) return;
			for (const auto& pose : poses) {
				const auto actor = RE::TESForm::LookupByID<RE::Actor>(pose.actor);
				if (!actor || actor->IsPlayerRef() || actor->IsDead() || actor->IsDisabled() || CellId(actor) != pose.cell || InAnyThread(actor) ||
					actor->GetPosition().GetDistance(pose.inScene) > 32.0f) continue;
				actor->SetPosition(pose.before, true);
				actor->SetAngle(pose.angle);
				logger::info("watch load: restored actor {:08X} to their pre-watch position", pose.actor);
			}
		});
	}
}
