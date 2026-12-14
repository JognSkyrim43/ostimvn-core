// OSV::Scene: swap places at the end of a seated watch (docs/api.md section 12, "Swap places").
//
// Watch thread n = [A, B], the player's seat thread 0 = [player]. An end beat with then: { story: S, swap: "A" } ends the
// watch with the player in A's slot of the main scene and A on the chair, and S plays: an ordinary player story whose
// setup.seat.who is the role A plays in it.
//  - Preflight (page op "swap_check", before the page completes the story; changes nothing). A refusal keeps the beat
//    and its choices, with a corner message "You can't swap places. <reason>".
//  - Run (page op "swap", after the page completed the story): one handoff, step by step, each step acked before the
//    next, under the page's black curtain:
//      1 snapshot: speed, excitement, worn clothes, the main scene's centre and facing, its furniture
//      2 the seat ends (StopScene(0); the player is free once thread 0 is gone)
//      3 the player is moved to the main scene's centre (a scene without furniture centres on the player)
//      4 same: MigrateThread(n, [player in A's slot, B]) keeps the node; rebuild (the player's sex doesn't fit A's
//        slot in the live node: OStim's migration never checks): StopScene(n), then a new player thread with S's
//        opening. Ack: Decide binds S on the player's thread (SwapBound)
//      5 rebuild: excitement and clothes back once the new thread runs (M0: a value set before that is lost)
//      6 A's own seat thread on the chair, with S's seat scene for A's sex; the NPC climax guard goes on it
//    One deadline: 15 s from step 2 to step 4's ack. A failure before the ack is handled once (Fail).
//  - Deadlock rule: nothing here runs inside an OStim callback; MigrateThread always gets a callback, which queues.
#include "SceneInternal.h"
#include "SwapPlan.h"
#include "Summon.h"

namespace OSV::Scene
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using Var = RE::BSScript::Variable;
		using RoleMap = std::map<std::string, RE::Actor*>;
		constexpr int           kDeadlineMs = 15000;   // step 2 to step 4's ack
		constexpr int           kMainGoneMs = 3000;    // rebuild: the old main thread is gone
		constexpr int           kSeatLiveMs = 3000;    // the leaver's seat runs
		constexpr int           kCurtainMs = 300;      // after the bind (same mode)
		constexpr int           kExcitementMs = 500;   // after the bind: the thread runs (rebuild)
		constexpr int           kClothesMs = 1500;     // after the bind: OStim's redress of the old thread has run
		constexpr std::int32_t  kNpcSeatMs = 3600000;  // the leaver's seat thread: OStim's NPC timer (ms); it ends with the story
		constexpr const char*   kMetaSeat = "osv:seat:";

		struct Plan
		{
			std::string why;          // "" = the swap can run
			std::string story;        // then.story
			std::string beat;
			std::string role;         // then.swap: the watch's role who leaves
			RE::Actor*  leaver = nullptr;
			std::vector<RE::Actor*> order;   // the main scene after the swap (live slots; rebuild: as S's version wants them)
			SwapPlan::Mode mode = SwapPlan::Mode::Same;
			Scripts::Pick pick;       // S's version, its cast (the seat role included)
			std::string seatRole;     // S's setup.seat.who
			std::string seatScene;    // OStim's spelling ("" = OStim's pick)
			std::string start;        // S's opening scene
			RE::ObjectRefHandle chair;
			std::string node;         // the live node
		};

		struct Run
		{
			bool          on = false;
			bool          failed = false;
			std::uint64_t gen = 0;
			int           step = 0;
			bool          mainTouched = false;   // step 4 began: the watch is gone
			Plan          plan;
			std::string   run;                   // the watch's osv:run (the new player thread carries it)
			std::uint32_t mainThread = 0;
			RE::FormID    leaver = 0;
			std::string   leaverName;
			std::vector<RE::FormID> order;
			RE::ObjectRefHandle furniture;       // the main scene's (rebuild)
			RE::NiPoint3  centre;
			float         heading = 0.0f;
			std::int32_t  speed = -1;
			std::map<RE::FormID, float> excitement;
			std::map<RE::FormID, std::uint32_t> worn;   // biped slot masks worn before the handoff
			Clock::time_point t0, stepAt;
		};
		Run           g_run;
		std::uint64_t g_runGen = 0;
		int           g_forceFail = 0;   // dev: OSVCall swapfail <step>

		// the leaver on the chair, in their own NPC thread, while the swap's story plays
		struct NpcSeat
		{
			std::uint32_t thread = 0;
			RE::FormID    actor = 0;
			std::string   role;
			std::string   scene;   // what OStim VN set (GetCurrentSceneID is wrong for NPC threads)
			std::uint64_t epoch = 0;
			bool          bound = false;
		};
		NpcSeat g_npc;

		// swap_check passed: the page completes the watch story next and then sends "swap". That end hands the watch
		// start's summons on to the swap's story (Summon::CarryToJoin, as a join does): retired there, they would be
		// removed while the handoff has them between threads. carried: the end took them (SwapCarriesSummons).
		struct Armed
		{
			std::string   script, beat, run;
			std::uint64_t epoch = 0;
			bool          carried = false;
		};
		Armed g_armed;

		long long Ms(Clock::time_point a_from) { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - a_from).count(); }

		bool Live(std::uint64_t a_gen) { return g_run.on && !g_run.failed && g_run.gen == a_gen; }

		void After(int a_ms, std::function<void()> a_fn)
		{
			std::thread([a_ms, fn = std::move(a_fn)]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
				SKSE::GetTaskInterface()->AddTask(fn);
			}).detach();
		}

		void Curtain(bool a_on)
		{
			View::Send(json{ { "type", "curtain" }, { "data", { { "on", a_on } } } }.dump());
		}

		void StepOk(int a_step)
		{
			logger::info("swap: step {} ok in {} ms", a_step, Ms(g_run.stepAt));
			g_run.stepAt = Clock::now();
		}

		std::string Name(RE::Actor* a_actor)
		{
			const auto n = a_actor ? Str(a_actor->GetDisplayFullName()) : std::string();
			return n.empty() ? std::string("They") : n;
		}

		std::uint32_t WornMask(RE::Actor* a_actor)
		{
			std::uint32_t mask = 0;
			for (std::uint32_t i = 0; i < 32; ++i)
				if (a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << i))) mask |= 1u << i;
			return mask;
		}

		class VarCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit VarCallback(std::function<void(Var)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(Var a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([then = _then, r = std::move(a_result)]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(Var)> _then;
		};

		// the reason a version check gives, for the corner message
		std::string WhyText(const std::string& a_why, RE::Actor* a_leaver)
		{
			if (a_why == "seat") return "The next story has no seat for " + Name(a_leaver) + ".";
			if (a_why == "sexes" || a_why == "actors" || a_why == "placement") return "The next story has no version for this pairing.";
			if (a_why == "cast") return "The next story's cast isn't here.";
			if (a_why == "unknown-script") return "The next story isn't installed.";
			if (a_why == "pending") return "OStim VN is still reading the scenes. Try again in a moment.";
			if (a_why == "watch") return "The next story is a watch story.";
			return "The next story can't play (" + a_why + ").";
		}

		// ------------------------------------------------------------ preflight: the same checks for swap_check and swap
		Plan Preflight(const std::string& a_script, const std::string& a_beat)
		{
			Plan p;
			const auto no = [&p](std::string a_why) {
				p.why = std::move(a_why);
				return p;
			};
			if (g_watchReading) return no("The scene has already ended.");
			if (!Watching() || !g_thread || g_join.on || g_run.on || g_script != a_script) return no("This watch scene is no longer available.");
			const auto sc = Scripts::Get(a_script);
			const auto beats = sc.is_object() && sc.contains("beats") && sc["beats"].is_object() ? sc["beats"] : json::object();
			p.beat = Scripts::CanonicalBeat(a_script, a_beat);
			const auto beat = beats.contains(p.beat) ? beats[p.beat] : json();
			const auto then = beat.is_object() && beat.contains("then") && beat["then"].is_object() ? beat["then"] : json();
			p.story = then.is_object() ? then.value("story", std::string()) : std::string();
			p.role = then.is_object() && then.contains("swap") && then["swap"].is_string() ? then["swap"].get<std::string>() : std::string();
			if (p.beat != g_watchEndBeat || p.story.empty() || p.role.empty()) return no("You can't swap places from this beat.");

			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto live = Actors();
			const auto bound = g_roles.find(p.role);
			p.leaver = bound != g_roles.end() ? RE::TESForm::LookupByID<RE::Actor>(bound->second) : nullptr;
			if (!pc || !p.leaver || std::ranges::find(live, p.leaver) == live.end()) return no("The one who should take the seat isn't in the scene.");
			// the player: on our seat, or standing and free
			const bool seated = g_seat.phase == SeatPhase::Bound;
			if (g_seat.phase != SeatPhase::None && !seated) return no("Your seat is still starting.");
			if (!seated && InAnyThread(pc)) return no("You're in another scene.");
			if (pc->IsInCombat()) return no("A fight is going on.");
			const auto cell = CellId(pc);
			const float limit = static_cast<float>(GetSettings().watchDistance);
			for (const auto a : live) {
				if (a->IsInCombat()) return no("A fight is going on.");
				if (!a->Is3DLoaded() || CellId(a) != cell || pc->GetPosition().GetDistance(a->GetPosition()) > limit) return no(Name(a) + " is too far away.");
			}

			// the main scene after the swap: the player in the leaver's slot; the live node keeps them, or the scene is rebuilt
			const auto order = SwapPlan::Arrange<RE::Actor*>(live, p.leaver, pc);
			if (!order) return no("The scene's positions have changed.");
			p.node = g_watchScene;
			std::vector<char> sexes;
			for (const auto a : *order) sexes.push_back(SlotSex(a));
			const auto nodeSexes = Scenes::SlotSexes(p.node);
			p.mode = SwapPlan::ModeFor(nodeSexes ? *nodeSexes : std::vector<char>{}, sexes, Scenes::FitsSceneActors(p.node, *order, false, true));

			// the next story: the version for the new pairing, its seat role bound to the leaver by FormID (outside the slots)
			RoleMap roles;
			for (const auto& [r, f] : g_roles)
				if (const auto a = RE::TESForm::LookupByID<RE::Actor>(f); a && std::ranges::find(live, a) != live.end()) roles[r] = a;
			p.pick = Scripts::CheckSwap(p.story, *order, roles, p.leaver, p.mode == SwapPlan::Mode::Rebuild);
			if (!p.pick.why.empty()) return no(WhyText(p.pick.why, p.leaver));
			p.order = p.pick.actors.empty() ? *order : p.pick.actors;
			p.start = Scripts::StartScene(p.pick.id);
			// a rebuilt thread opens in S's opening scene: our own check (OStim would drop it and pick another)
			if (p.mode == SwapPlan::Mode::Rebuild && !p.start.empty() && Scenes::SlotTypes(p.start) && !Scenes::FitsSceneActors(p.start, p.order, true, true))
				return no("The next story's first position doesn't fit.");

			// the leaver's seat: S's setup.seat, the scene for their sex, the chair the player gets up from
			const auto setup = Scripts::Setup(p.pick.id);
			const auto seat = setup.contains("seat") && setup["seat"].is_object() ? setup["seat"] : json::object();
			p.seatRole = seat.value("who", std::string());
			const auto wanted = PickSeatScene(seat.contains("scene") ? seat["scene"] : json(), SlotSex(p.leaver));
			if (!wanted.empty()) {
				p.seatScene = SceneSpelling(wanted);
				if (p.seatScene.empty()) return no("OStim doesn't know the seat scene " + wanted + ".");
				if (const auto types = Scenes::SlotTypes(p.seatScene)) {
					if (types->size() != 1) return no("The seat scene " + p.seatScene + " is not for one actor.");
					if (!Scenes::FitsSceneActors(p.seatScene, { p.leaver }, true, true)) return no("The seat scene doesn't fit " + Name(p.leaver) + ".");
				}
			}
			if (seated && seat.value("furniture", std::string("chair")) != "none") p.chair = g_seat.chair;
			const auto needs = p.seatScene.empty() ? std::optional<std::string>{} : Scenes::FurnitureOf(p.seatScene);
			if (needs && !needs->empty() && *needs != "none" && !p.chair.get()) return no("There's no free seat for " + Name(p.leaver) + ".");

			std::string names;
			for (const auto a : p.order) names += (names.empty() ? "" : ", ") + (a == pc ? std::string("player") : Name(a));
			logger::info("swap: preflight {} mode {}: {} leaves for the seat, [{}] in node {}; seat {} ({}) on {}", p.pick.id, SwapPlan::ModeName(p.mode),
				Name(p.leaver), names, p.node, p.seatRole, p.seatScene.empty() ? "OStim's pick" : p.seatScene,
				p.chair.get() ? fmt::format("{:08X}", p.chair.get()->GetFormID()) : std::string("no furniture"));
			return p;
		}

		// ------------------------------------------------------------ the leaver's seat (step 6)
		void Aside(const std::string& a_why)
		{
			logger::warn("swap: step 6: {}; {} stands aside and the story plays without a seat", a_why, g_run.leaverName);
			Notify(g_run.leaverName + " stands aside.");
			g_npc = {};
			Push("swap seat aside", true);
		}

		void SeatLive(std::uint64_t a_gen, std::uint32_t a_id, int a_tries)
		{
			if (g_run.gen != a_gen || !g_active.load()) return;
			TA::ActorData ad[2]{};
			const auto n = g_thread && g_thread->IsThreadValid(a_id) ? g_thread->GetActors(a_id, ad, 2) : 0u;
			if (n == 1 && ad[0].formID == g_run.leaver) {
				g_npc.thread = a_id;
				g_npc.bound = true;
				Climax::SetWatchThread(a_id);   // the NPC climax guard: the seat doesn't end on the leaver's climax
				StepOk(6);
				logger::info("seat: {} sits in thread {} ({}); the climax guard follows it", g_run.leaverName, a_id, g_npc.scene.empty() ? "OStim's pick" : g_npc.scene);
				logger::info("swap: done in {} ms", Ms(g_run.t0));
				g_run.on = false;
				Push("swap seat", true);
				return;
			}
			if (a_tries * 100 >= kSeatLiveMs) {
				if (g_scene && g_thread && g_thread->IsThreadValid(a_id)) g_scene->StopScene(kPlugin, a_id);
				Aside("the seat thread did not run within 3 s");
				logger::info("swap: done in {} ms (without the seat)", Ms(g_run.t0));
				g_run.on = false;
				return;
			}
			After(100, [a_gen, a_id, a_tries]() { SeatLive(a_gen, a_id, a_tries + 1); });
		}

		void NpcSeatStart(std::uint64_t a_gen)
		{
			if (g_run.gen != a_gen || !g_active.load()) return;
			const auto done = [](const std::string& a_why) {
				Aside(a_why);
				logger::info("swap: done in {} ms (without the seat)", Ms(g_run.t0));
				g_run.on = false;
			};
			const auto actor = RE::TESForm::LookupByID<RE::Actor>(g_run.leaver);
			if (g_forceFail == 6) {
				g_forceFail = 0;
				return done("forced (OSVCall swapfail 6)");
			}
			if (!actor || InAnyThread(actor)) return done("they are in another scene");
			if (!g_threads) return done("OStim's plugin interface Threads (OStim 7.5.1+) is missing");
			std::vector<void*> list{ actor };
			const auto b = g_threads->createThreadBuilder(1, list.data());
			if (!b) return done("OStim refused them for a seat (createThreadBuilder)");
			const auto chair = g_run.plan.chair.get();
			if (chair) b->setFurniture(chair.get());
			else b->noFurniture();
			if (!g_run.plan.seatScene.empty() && !b->setStartingNodeSafe(g_run.plan.seatScene.c_str())) {
				b->cancel();
				return done("the seat scene " + g_run.plan.seatScene + " doesn't fit them" + (chair ? " on the chair" : ""));
			}
			b->noAutoMode();
			b->noUndressing();
			b->setDuration(kNpcSeatMs);
			b->setMetadataCSV((std::string(kMetaSeat) + Scripts::NewRunId() + ",ostimnet:ignore").c_str());
			g_npc = {};
			g_npc.actor = g_run.leaver;
			g_npc.role = g_run.plan.seatRole;
			g_npc.scene = g_run.plan.seatScene;
			g_npc.epoch = g_epoch.load();
			const auto id = b->start();
			logger::info("swap: step 6: {} to {} {}, scene {} -> thread {}", g_run.leaverName, chair ? "chair" : "no furniture",
				chair ? fmt::format("{:08X}", chair->GetFormID()) : std::string(), g_npc.scene.empty() ? "(OStim's pick)" : g_npc.scene, id);
			if (id < 0) {
				g_npc = {};
				return done("OStim could not start the seat");
			}
			SeatLive(a_gen, static_cast<std::uint32_t>(id), 0);
		}

		// ------------------------------------------------------------ failure before step 4's ack: handled once
		void Fail(int a_step, const std::string& a_why)
		{
			if (!g_run.on || g_run.failed) return;
			g_run.failed = true;
			logger::warn("swap: failed at {}: {}", a_step, a_why);
			Curtain(false);
			// the next story never played: its run ends with status 0 (the watch story stays completed)
			Scripts::SendRunEnd(g_run.plan.pick.id, Scripts::NewRunId(), 0.0f);
			if (!g_run.mainTouched) {
				// the main scene is untouched: the NPCs carry on as after `leave`
				Notify("You can't swap places. They carry on without you.");
				// the watch story completed: its summons leave once the NPCs' scene is over, as after any watch
				Summon::FinishJoined(g_run.run, true);
				if (Watching()) TeardownWatch("the swap failed", true, true, false);
				g_run.on = false;
				return;
			}
			g_join = {};
			ClearPendingScript(g_run.run);
			Summon::FinishJoined(g_run.run, false);
			Notify("The scene could not continue.");
			g_run.on = false;
			// a player thread that started without the story: ended (its end event closes the page)
			if (g_active.load() && g_threadId.load() == 0 && g_thread && g_thread->IsThreadValid(0)) {
				std::string err;
				if (!Stop(err)) logger::warn("swap: the player's scene could not be ended: {}", err);
				return;
			}
			// the old main thread still runs (the migration failed): the NPCs carry on (climax allowed, auto mode)
			if (g_thread && g_thread->IsThreadValid(g_run.mainThread)) {
				if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
					for (const auto f : g_run.order) {
						RE::Actor* a = RE::TESForm::LookupByID<RE::Actor>(f);
						if (!a || a->IsPlayerRef()) continue;
						RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
						auto args = RE::MakeFunctionArguments(std::move(a));
						vm->DispatchStaticCall("OActor", "PermitClimax", args, none);
					}
				}
				if (g_scene) g_scene->SetAutoMode(kPlugin, g_run.mainThread, true);
			}
			if (!g_active.exchange(false)) return;
			const auto epoch = g_epoch.load();
			++g_epoch;
			ChainClear();
			Quests::AbortBoundRun(epoch);
			Camera::WatchEnd("swap failed");
			SelectStory({});
			g_test.clear();
			g_roles.clear();
			g_owned = false;
			g_offers = json::array();
			View::Send(R"({"type":"end","data":{}})");
			View::SetCursor(false, "swap failed");
			View::Hide("swap failed");
		}

		// ------------------------------------------------------------ step 4: the main scene
		void Rebuild(std::uint64_t a_gen, int a_tries)
		{
			if (!Live(a_gen)) return;
			bool gone = g_thread && !g_thread->IsThreadValid(g_run.mainThread);
			for (const auto f : g_run.order)
				if (const auto a = RE::TESForm::LookupByID<RE::Actor>(f); gone && a && InAnyThread(a)) gone = false;
			if (!gone) {
				if (a_tries * 100 >= kMainGoneMs) return Fail(4, "the old main scene did not close within 3 s");
				return After(100, [a_gen, a_tries]() { Rebuild(a_gen, a_tries + 1); });
			}
			logger::info("swap: step 4: the old main scene closed after {} ms", Ms(g_run.stepAt));
			if (!g_threads) return Fail(4, "OStim's plugin interface Threads (OStim 7.5.1+) is missing");
			std::vector<void*> list;
			for (const auto f : g_run.order)
				if (const auto a = RE::TESForm::LookupByID<RE::Actor>(f)) list.push_back(a);
			if (list.size() != g_run.order.size()) return Fail(4, "an actor is gone");
			const auto b = g_threads->createThreadBuilder(static_cast<std::uint32_t>(list.size()), list.data());
			if (!b) return Fail(4, "OStim refused the actors (createThreadBuilder)");
			if (const auto f = g_run.furniture.get()) b->setFurniture(f.get());
			else b->noFurniture();
			const auto& start = g_run.plan.start;
			if (!start.empty()) {
				const auto spelled = SceneSpelling(start);
				if (spelled.empty() || !b->setStartingNodeSafe(spelled.c_str()))
					logger::warn("swap: step 4: OStim says the actors don't fulfil {} in this order; it picks the opening itself", start);
			}
			b->noAutoMode();
			b->noUndressing();   // the clothes as they were come back after the bind (step 5)
			b->setMetadataCSV((std::string(kMetaRun) + g_run.run + ",ostimnet:ignore").c_str());
			const auto id = b->start();   // a player thread: 0 at once, live ~0.75 s later (M0)
			logger::info("swap: step 4: the player's thread starts ({} actors, opening {}) -> {}", list.size(), start.empty() ? "OStim's pick" : start, id);
			if (id < 0) Fail(4, "OStim could not start the player's scene");
		}

		void MainStep(std::uint64_t a_gen)
		{
			if (!Live(a_gen)) return;
			g_run.step = 4;
			// the main thread must still be the one the preflight saw
			const auto live = Actors();
			std::vector<RE::FormID> now;
			for (const auto a : live) now.push_back(a->GetFormID());
			auto expected = g_run.order;
			std::ranges::replace(expected, RE::PlayerCharacter::GetSingleton()->GetFormID(), g_run.leaver);
			std::ranges::sort(now);
			std::ranges::sort(expected);
			if (!g_thread->IsThreadValid(g_run.mainThread) || now != expected) return Fail(4, "the main scene changed or ended during the handoff");
			if (g_forceFail == 4) {
				g_forceFail = 0;
				g_run.mainTouched = true;
				ClearWatch();
				return Fail(4, "forced (OSVCall swapfail 4)");
			}
			// the player's thread that comes next carries the watch's run and plays S (Decide: the join path, with the seat role)
			{
				PendingRequest req;
				req.script = g_run.plan.pick.id;
				req.run = g_run.run;
				req.generation = LoadGeneration();
				req.roles = FormIds(g_run.plan.pick.roles);
				req.actors = g_run.order;
				req.start = g_run.plan.start;
				req.seatRole = g_run.plan.seatRole;
				req.seatActor = g_run.leaver;
				std::scoped_lock l(g_requestLock);
				g_request = std::move(req);
			}
			g_join = { true, g_run.run, g_epoch.load() };
			g_run.mainTouched = true;
			Camera::WatchEnd("swap", Camera::WatchExit::Join);
			ClearWatch();   // the watch thread's events are ignored from here
			if (g_run.plan.mode == SwapPlan::Mode::Same) {
				const auto gen = a_gen;
				auto* ctx = new std::uint64_t(gen);
				const auto done = [](std::int32_t a_new, void* a_ctx) {
					const std::unique_ptr<std::uint64_t> g(static_cast<std::uint64_t*>(a_ctx));
					SKSE::GetTaskInterface()->AddTask([a_new, gen = *g]() {
						if (!Live(gen)) return;
						if (a_new < 0) return Fail(4, "OStim could not migrate the main scene");
						logger::info("swap: step 4: OStim migrated the main scene to thread {}", a_new);
					});
				};
				// OStim calls back even on a synchronous refusal: it owns ctx then too
				const auto r = g_thread->MigrateThread(g_run.mainThread, g_run.order.data(), static_cast<std::uint32_t>(g_run.order.size()), done, ctx, 500);
				logger::info("swap: step 4: thread {} migrates with the player in {}'s slot{}", g_run.mainThread, g_run.leaverName, r < 0 ? " (refused)" : "");
				return;
			}
			const auto r = g_scene ? g_scene->StopScene(kPlugin, g_run.mainThread) : SA::APIResult::Failed;
			logger::info("swap: step 4: rebuild: the main scene (thread {}) stops{}", g_run.mainThread, r == SA::APIResult::OK ? "" : ": OStim refused StopScene");
			if (r != SA::APIResult::OK) return Fail(4, "OStim refused to stop the main scene");
			Rebuild(a_gen, 0);
		}

		// ------------------------------------------------------------ steps 2 and 3: the player gets up and goes to the centre
		void MoveStep(std::uint64_t a_gen)
		{
			if (!Live(a_gen)) return;
			g_run.step = 3;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			pc->SetPosition(g_run.centre, true);
			pc->SetAngle(RE::NiPoint3{ 0.0f, 0.0f, g_run.heading });
			const auto off = pc->GetPosition().GetDistance(g_run.centre);
			if (off > 30.0f) logger::warn("swap: step 3: the player is {:.0f} units from the main scene's centre after the move", off);
			StepOk(3);
			MainStep(a_gen);
		}

		void SeatStep(std::uint64_t a_gen)
		{
			if (!Live(a_gen)) return;
			g_run.step = 2;
			g_run.stepAt = Clock::now();
			After(kDeadlineMs, [a_gen]() {
				if (Live(a_gen) && g_run.step <= 4) Fail(g_run.step, "no player scene within 15 s");
			});
			if (g_forceFail == 2) {
				g_forceFail = 0;
				return Fail(2, "forced (OSVCall swapfail 2)");
			}
			SeatStand("swap", [a_gen](bool a_free) {
				if (!Live(a_gen)) return;
				if (!a_free) return Fail(2, "the player is still in the seat thread");
				StepOk(2);
				// OStim resets a freed actor's position on its own task: the move comes one task later
				SKSE::GetTaskInterface()->AddTask([a_gen]() { MoveStep(a_gen); });
			});
		}

		// ------------------------------------------------------------ step 1: what has to survive the handoff
		void Snapshot(std::uint64_t a_gen)
		{
			const auto thread = g_run.mainThread;
			g_run.speed = g_thread->GetCurrentSpeed(thread);
			TA::ActorData ad[8]{};
			const auto n = g_thread->GetActors(thread, ad, 8);
			for (std::uint32_t i = 0; i < n; ++i) g_run.excitement[ad[i].formID] = ad[i].excitement;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (g_seat.phase == SeatPhase::Bound && g_thread->IsThreadValid(0)) {
				TA::ActorData me[1]{};
				if (g_thread->GetActors(0, me, 1) == 1 && me[0].formID == pc->GetFormID()) g_run.excitement[me[0].formID] = me[0].excitement;
			}
			for (const auto f : g_run.order)
				if (const auto a = RE::TESForm::LookupByID<RE::Actor>(f)) g_run.worn[f] = WornMask(a);
			// a scene without furniture centres on its first actor's place (an NPC thread) or on the player (a player
			// thread): the player goes where slot 0 stands now, facing as they face
			const auto live = Actors();
			if (!live.empty()) {
				g_run.centre = live.front()->GetPosition();
				g_run.heading = live.front()->GetAngle().z;
			}
			const auto withFurniture = [a_gen](Var a_r) {
				if (!Live(a_gen)) return;
				if (!a_r.IsNoneObject() && a_r.IsObject() && a_r.GetObject())
					if (const auto ref = a_r.Unpack<RE::TESObjectREFR*>()) {
						g_run.furniture = ref->CreateRefHandle();
						g_run.centre = ref->GetPosition();
					}
				logger::info("swap: step 1: speed {}, {} excitement value(s), furniture {}", g_run.speed, g_run.excitement.size(),
					g_run.furniture.get() ? fmt::format("{:08X}", g_run.furniture.get()->GetFormID()) : std::string("none"));
				StepOk(1);
				SeatStep(a_gen);
			};
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new VarCallback(withFurniture) };
			const auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(thread));
			if (!vm || !vm->DispatchStaticCall("OThread", "GetFurniture", args, cb)) withFurniture(Var());
		}

		// ------------------------------------------------------------ step 5 (after the bind): what the rebuild lost
		void Restore(std::uint64_t a_gen, std::uint64_t a_epoch)
		{
			if (g_run.gen != a_gen || g_epoch.load() != a_epoch || !g_active.load()) return;
			const bool rebuilt = g_run.plan.mode == SwapPlan::Mode::Rebuild;
			const auto pc = RE::PlayerCharacter::GetSingleton()->GetFormID();
			json ops = json::array();
			for (const auto& [f, v] : g_run.excitement)
				if (f != g_run.leaver && (rebuilt || f == pc)) ops.push_back({ { "formId", f }, { "act", "excitement" }, { "value", v } });
			std::string err;
			if (!ops.empty() && !ActorOps(ops, err)) logger::warn("swap: step 5: excitement: {}", err);
			else if (!ops.empty()) logger::info("swap: step 5: excitement back for {} actor(s)", ops.size());
		}

		void RestoreClothes(std::uint64_t a_gen, std::uint64_t a_epoch)
		{
			if (g_run.gen != a_gen || g_epoch.load() != a_epoch || !g_active.load()) return;
			const bool rebuilt = g_run.plan.mode == SwapPlan::Mode::Rebuild;
			const auto pc = RE::PlayerCharacter::GetSingleton()->GetFormID();
			json list = json::array();
			for (const auto& [f, before] : g_run.worn) {
				if (!rebuilt && f != pc) continue;   // a migration keeps the NPCs' clothes itself
				const auto a = RE::TESForm::LookupByID<RE::Actor>(f);
				if (!a) continue;
				// what OStim put back on when the old thread freed them, and was off before: off again
				if (const auto off = WornMask(a) & ~before) list.push_back({ { "formId", f }, { "dress", false }, { "mask", off } });
			}
			std::string err;
			if (!list.empty() && !Clothes(list, err)) logger::warn("swap: step 5: clothes: {}", err);
			else logger::info("swap: step 5: clothes as before for {} actor(s)", list.size());
		}
	}

	namespace detail
	{
		bool SwapBusy() { return g_run.on && !g_run.failed && g_run.step < 5; }

		void SwapBound(std::uint32_t a_id)
		{
			if (!g_run.on || g_run.failed || g_run.step != 4) return;
			const auto gen = g_run.gen;
			if (g_script.empty()) return Fail(4, "the next story could not bind on the player's scene");
			g_run.step = 5;
			StepOk(4);
			const auto epoch = g_epoch.load();
			const bool rebuilt = g_run.plan.mode == SwapPlan::Mode::Rebuild;
			// a migration keeps the speed only on paper: set it again (the page's first beat may change it after)
			if (g_run.speed >= 0 && g_thread->GetCurrentSpeed(a_id) != g_run.speed) {
				std::string err;
				if (!SetSpeed(g_run.speed, err)) logger::warn("swap: speed {}: {}", g_run.speed, err);
			}
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!g_run.furniture.get()) {
				const auto off = pc->GetPosition().GetDistance(g_run.centre);
				if (off > 150.0f) logger::warn("swap: anchor: the player is {:.0f} units from the old main scene's centre", off);
			}
			After(kExcitementMs, [gen, epoch]() { Restore(gen, epoch); });
			After(kClothesMs, [gen, epoch]() { RestoreClothes(gen, epoch); });
			// the curtain: rebuild holds it until the clothes are back (no redress flicker), same lifts it at once
			After(rebuilt ? kClothesMs + kCurtainMs : kCurtainMs, [gen]() {
				if (g_run.gen == gen) Curtain(false);
			});
			SKSE::GetTaskInterface()->AddTask([gen]() { NpcSeatStart(gen); });   // after Decide has finished
		}

		void SwapLost(const char* a_why)
		{
			if (g_run.on && !g_run.failed && g_run.step == 4) Fail(4, a_why);
		}

		void SwapTick()
		{
			if (!g_npc.bound) return;
			TA::ActorData ad[2]{};
			const bool alive = g_thread && g_thread->IsThreadValid(g_npc.thread) && g_thread->GetActors(g_npc.thread, ad, 2) == 1 && ad[0].formID == g_npc.actor;
			if (alive) return;
			logger::info("seat: {}'s seat scene ended (thread {}); the story goes on without it", ActorName(g_npc.actor), g_npc.thread);
			Climax::SetWatchThread(0);
			g_npc = {};
			Push("npc seat ended", true);
		}

		void SwapSceneEnded()
		{
			if (g_run.on && !g_run.failed) {
				logger::warn("swap: the story's scene ended during the handoff (step {})", g_run.step);
				g_run.on = false;
				Summon::FinishJoined(g_run.run, false);   // still the watch's run until the next story binds
			}
			if (!g_npc.bound) return;
			TA::ActorData ad[2]{};
			if (g_thread && g_thread->IsThreadValid(g_npc.thread) && g_thread->GetActors(g_npc.thread, ad, 2) == 1 && ad[0].formID == g_npc.actor) {
				if (g_scene) g_scene->StopScene(kPlugin, g_npc.thread);
				logger::info("seat: {} gets up (the story's scene ended)", ActorName(g_npc.actor));
			}
			Climax::SetWatchThread(0);
			g_npc = {};
		}

		bool SwapCarriesSummons(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat)
		{
			if (g_armed.run.empty() || g_armed.carried || g_armed.epoch != a_epoch || g_armed.script != a_script ||
				g_armed.run != g_watchRun || g_armed.beat != Scripts::CanonicalBeat(a_script, a_beat)) return false;
			g_armed.carried = true;
			const auto run = g_armed.run;
			logger::info("swap: the watch story {} ends for the swap: its summons go on to the next story", a_script);
			// the page never sent "swap": the summons finish as the completed watch story's would have
			After(kDeadlineMs, [run]() {
				if (!g_armed.carried || g_armed.run != run) return;
				g_armed = {};
				logger::warn("swap: no swap followed the watch story's end; its summons leave as after any watch");
				Summon::FinishJoined(run, true);
			});
			return true;
		}

		void SwapReset()
		{
			if (g_run.on || g_npc.bound) logger::info("swap: a game loads; OStim closes the threads");
			g_armed = {};
			g_run = {};
			g_run.gen = ++g_runGen;
			g_npc = {};
			g_forceFail = 0;
		}

		RE::Actor* NpcSeatActor()
		{
			return g_npc.bound && g_epoch.load() == g_npc.epoch ? RE::TESForm::LookupByID<RE::Actor>(g_npc.actor) : nullptr;
		}

		std::vector<RE::Actor*> StoryActors()
		{
			auto out = Actors();
			if (const auto a = NpcSeatActor(); a && std::ranges::find(out, a) == out.end()) out.push_back(a);
			return out;
		}

		void NpcSeatState(json& a_state)
		{
			const auto actor = NpcSeatActor();
			if (!actor || !g_thread || !g_thread->IsThreadValid(g_npc.thread)) return;
			TA::ActorData ad[1]{};
			if (g_thread->GetActors(g_npc.thread, ad, 1) != 1) return;
			// in the actor list (after the main scene's slots, marked seat): names, portraits, beat ops and climaxes reach them
			if (a_state.contains("actors") && a_state["actors"].is_array())
				a_state["actors"].push_back({ { "formId", ad[0].formID }, { "id", Characters::IdOf(actor) }, { "name", ActorName(ad[0].formID) },
					{ "female", ad[0].isFemale }, { "excitement", static_cast<int>(ad[0].excitement + 0.5f) }, { "climaxes", ad[0].timesClimaxed },
					{ "player", false }, { "seat", true } });
			a_state["seat"] = { { "phase", "seated" }, { "bound", true }, { "npc", true }, { "who", g_npc.role }, { "formId", g_npc.actor },
				{ "name", ActorName(g_npc.actor) }, { "sex", std::string(1, SlotSex(actor) == 'F' ? 'F' : 'M') }, { "scene", g_npc.scene },
				{ "node", Str(g_thread->GetCurrentNodeName(g_npc.thread)) }, { "speed", g_thread->GetCurrentSpeed(g_npc.thread) },
				{ "maxSpeed", g_thread->GetMaxSpeed(g_npc.thread) }, { "excitement", static_cast<int>(ad[0].excitement + 0.5f) },
				{ "climaxes", ad[0].timesClimaxed }, { "focus", "main" }, { "canFocus", false } };
		}

		// page op "seat" in the swap's story: the beat's seat fields go to the leaver's seat thread
		bool NpcSeatOp(const json& a_args, std::string& a_err)
		{
			RE::Actor* actor = NpcSeatActor();
			const auto id = g_npc.thread;
			if (!actor || !g_thread || !g_thread->IsThreadValid(id)) {
				a_err = "no seat";
				return false;
			}
			std::vector<std::string> done;
			if (a_args.contains("scene")) {
				const auto scene = PickSeatScene(a_args["scene"], SlotSex(actor));
				const auto spelled = SceneSpelling(scene);
				if (spelled.empty()) {
					a_err = "OStim has no scene '" + scene + "'";
					return false;
				}
				if (const auto types = Scenes::SlotTypes(spelled); types && types->size() != 1) {
					a_err = "seat scene " + spelled + " is not for one actor";
					return false;
				}
				if (Lower(spelled) != Lower(g_npc.scene)) {
					const bool nav = g_thread->NavigateToScene(id, spelled.c_str()) == TA::APIResult::OK;
					if (!nav && g_thread->NavigateToSearchResult(id, spelled.c_str()) != TA::APIResult::OK) {
						a_err = "OStim refused the seat scene " + spelled;
						return false;
					}
					g_npc.scene = spelled;
					done.push_back(std::string(nav ? "navigate " : "jump ") + spelled);
				}
			}
			if (const auto it = a_args.find("speed"); it != a_args.end() && it->is_number_integer()) {
				const auto speed = std::clamp(it->get<int>(), 0, std::max(0, g_thread->GetMaxSpeed(id)));
				if (g_thread->SetSpeed(id, speed) == TA::APIResult::OK) done.push_back("speed " + std::to_string(speed));
			}
			if (a_args.value("climax", std::string()) == "now") {
				if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
					RE::Actor* a = actor;
					auto args = RE::MakeFunctionArguments(std::move(a), bool{ true });
					if (vm->DispatchStaticCall("OActor", "Climax", args, none)) done.push_back("climax now");
				}
			}
			if (const auto it = a_args.find("undress"); it != a_args.end() && SeatClothes(actor, *it, false)) done.push_back("undress");
			if (const auto it = a_args.find("dress"); it != a_args.end() && SeatClothes(actor, *it, true)) done.push_back("dress");
			std::string list;
			for (const auto& d : done) list += (list.empty() ? "" : ", ") + d;
			logger::info("seat: beat {}: {}: {}", a_args.value("beat", std::string("?")), ActorName(g_npc.actor), list.empty() ? "nothing to change" : list);
			return true;
		}
	}

	void SwapCheck(const std::string& a_script, const std::string& a_beat, std::function<void(std::string)> a_done)
	{
		const auto p = Preflight(a_script, a_beat);
		if (!p.why.empty()) {
			logger::info("swap: refused: {}", p.why);
			Notify("You can't swap places. " + p.why);
		}
		// a stale arm whose summons were carried is finished by its own timer
		if (!g_armed.carried) g_armed = p.why.empty() ? Armed{ a_script, p.beat, g_watchRun, g_epoch.load() } : Armed{};
		a_done(p.why);
	}

	void Swap(const std::string& a_script, const std::string& a_beat, std::function<void(std::string)> a_done)
	{
		auto p = Preflight(a_script, a_beat);
		const auto carried = g_armed.carried ? std::exchange(g_armed, {}).run : std::string();
		if (!p.why.empty()) {
			// after the commit (the page completed the watch story): the next story fails, the NPCs carry on
			logger::warn("swap: refused after the story completed: {}", p.why);
			Notify("You can't swap places. " + p.why);
			// the watch's summons leave as after any completed watch (once the NPCs' scene is over)
			if (!carried.empty()) Summon::FinishJoined(carried, true);
			if (!p.story.empty()) Scripts::SendRunEnd(Scripts::CanonicalId(p.story), Scripts::NewRunId(), 0.0f);
			if (Watching()) TeardownWatch("the swap was refused", true, true, false);
			return a_done(p.why);
		}
		const auto gen = ++g_runGen;
		g_run = {};
		g_run.on = true;
		g_run.gen = gen;
		g_run.step = 1;
		g_run.t0 = g_run.stepAt = Clock::now();
		g_run.run = g_watchRun;
		g_run.mainThread = g_threadId.load();
		g_run.leaver = p.leaver->GetFormID();
		g_run.leaverName = Name(p.leaver);
		for (const auto a : p.order) g_run.order.push_back(a->GetFormID());
		g_run.plan = std::move(p);
		logger::info("swap: start: {} -> {} ({} mode)", g_script, g_run.plan.pick.id, SwapPlan::ModeName(g_run.plan.mode));
		a_done({});
		Curtain(true);
		Snapshot(gen);
	}

	void SwapForceFail(int a_step)
	{
		g_forceFail = a_step == 2 || a_step == 4 || a_step == 6 ? a_step : 0;
		logger::info("swap: dev: the next swap fails at step {}", g_forceFail);
	}
}
