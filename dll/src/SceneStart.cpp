// OSV::Scene: start requests (OStimVN.Start / StartScript: the readiness check, the pending run), the page's Play
// button, and a story's `then` (Chain: the same thread moves on to the next story).
#include "SceneInternal.h"

#include "DestinationRoute.h"

namespace OSV::Scene
{
	namespace
	{
		// "" = the world is ready to start a scene in; else why not. Must run on the game thread: the UI menu map, the
		// parent cells and the 3D are written there (a Papyrus native runs on a VM thread, where reading them races
		// with a cell change). The cast comes as form ids, not pointers, so a cell that unloaded meanwhile is not read.
		std::string StartBlockerOnGame(const StartGuard::Cast& a_cast)
		{
			if (const auto ui = RE::UI::GetSingleton()) {
				if (ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)) return "loading-screen";
				if (ui->IsMenuOpen(RE::FaderMenu::MENU_NAME)) return "fade";
			}
			const auto player = RE::PlayerCharacter::GetSingleton();
			std::vector<RE::Actor*> all;
			for (const auto id : a_cast) {
				const auto a = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!a) return "an actor of the cast is not loaded";
				all.push_back(a);
			}
			if (player && std::ranges::find(all, player) == all.end()) all.push_back(player);
			for (const auto a : all) {
				const auto cell = a->GetParentCell();
				const std::string who = a == player ? "the player" : ActorName(a->GetFormID());
				if (!cell || !cell->IsAttached()) return who + " is not in a loaded cell";
				if (!a->Is3DLoaded()) return who + " has no 3D loaded";
			}
			return {};
		}

		StartGuard::Readiness g_readiness;   // written on the game thread, read by StartBlocker on VM threads
	}

	std::string StartBlocker(const std::string& a_script)
	{
		StartGuard::Cast cast;
		if (const auto last = Scripts::LastPick(Scripts::CanonicalId(a_script)))
			for (const auto a : last->actors) if (a) cast.push_back(a->GetFormID());
		const auto main = RE::Main::GetSingleton();
		const auto generation = LoadGeneration();
		std::string why;
		if (main && main->GetMainRuntimeData().threadID == GetCurrentThreadId()) {
			why = StartBlockerOnGame(cast);
			g_readiness.Publish(cast, generation, why, StartGuard::Clock::now());
		} else {
			// a VM thread: never wait for the game thread (it waits on the VM within a frame). Return the latest snapshot
			// and queue a refresh; the Papyrus loop polls again 0.1 s later. A refresh that runs after a load is dropped.
			why = g_readiness.Query(cast, generation, StartGuard::Clock::now(), [generation](StartGuard::Cast a_key) {
				SKSE::GetTaskInterface()->AddTask([key = std::move(a_key), generation] {
					if (LoadGeneration() != generation) return;
					g_readiness.Publish(key, generation, StartBlockerOnGame(key), StartGuard::Clock::now());
				});
			});
		}
		if (!why.empty()) logger::debug("start guard: '{}' blocked: {}", a_script, why);
		return why;
	}

	namespace
	{
		std::string RefusalNoticeFor(const std::string& a_why)
		{
			const auto game = RE::GetINISetting("sLanguage:General");
			const auto name = game && game->GetType() == RE::Setting::Type::kString ? game->GetString() : nullptr;
			const auto& text = OverlayLanguage::RefusalStrings(PageSettings().value("lang", "auto"), FoldId(name ? name : ""));
			return OverlayLanguage::RefusalNotice(text, a_why);
		}
	}

	void StartRefused(const std::string& a_script, const std::string& a_questRun, const std::string& a_why)
	{
		logger::warn("start guard: '{}' refused after {} s: {}", a_script, StartGuard::kWaitMs / 1000, a_why);
		// a Papyrus native (VM thread): Quests' start state is the game thread's
		if (!a_questRun.empty()) SKSE::GetTaskInterface()->AddTask([a_questRun] { Quests::FailRun(a_questRun); });
		if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			const auto args = RE::MakeFunctionArguments(RE::BSFixedString(RefusalNoticeFor(a_why)));
			vm->DispatchStaticCall("Debug", "Notification", args, none);
		}
	}

	void DestinationRefused(const std::string& a_script, const std::string& a_questRun, const std::string& a_why)
	{
		// every StartScript / StartAtDestination refusal (OSVCall start too): the detail of "sexes" / "requirements"
		Scripts::ReportRefusal(a_script, a_why, true);
		if (a_questRun.empty()) return;
		// a Papyrus native (VM thread): Quests' start state and the backoff are the game thread's
		SKSE::GetTaskInterface()->AddTask([a_script, a_questRun, a_why, notice = RefusalNoticeFor(a_why)] {
			Quests::RefusedAtDestination(a_questRun, a_script, a_why, notice);
		});
	}

	// a Papyrus native (OStimVN.Start), on a VM thread: builds the request, swaps it in under g_requestLock, and queues
	// the end of a request it replaces onto the game thread (Quests' start state and the run-end events live there)
	std::string SetPendingScript(const std::string& a_id, const std::string& a_questRun)
	{
		const auto script = Scripts::CanonicalId(a_id);
		if (!a_questRun.empty() && (!Quests::CanStartRun(a_questRun, script) || a_questRun == PendingCopy().run)) return {};
		PendingRequest req;
		req.script = script;
		req.run = a_questRun.empty() ? Scripts::NewRunId() : a_questRun;
		req.questRun = a_questRun;
		req.generation = LoadGeneration();
		req.since = std::chrono::steady_clock::now();
		// the cast as StartScript bound it (OrderActors), checked against the actors OStim really starts (Decide)
		if (const auto last = Scripts::LastPick(script)) {
			req.roles = FormIds(last->roles);
			for (const auto a : last->actors) req.actors.push_back(a->GetFormID());
		}
		req.start = Scripts::StartScene(script);
		req.watchCell = Scripts::IsWatch(script) ? CellId(RE::PlayerCharacter::GetSingleton()) : 0;
		req.watchPoses = CaptureWatchPoses(req.watchCell);
		const auto run = req.run;
		const auto generation = req.generation;
		PendingRequest old;
		{
			std::scoped_lock l(g_requestLock);
			if (!a_questRun.empty() && g_request.run == a_questRun) return {};
			old = std::exchange(g_request, std::move(req));
		}
		if (!old.script.empty()) {
			logger::warn("OStimVN.Start: script {} never started; replaced by {}", old.script, script);
			const bool legacy = old.script != script || !a_questRun.empty();
			SKSE::GetTaskInterface()->AddTask([old = std::move(old), legacy] {
				if (old.questRun.empty()) Scripts::SendRunEnd(old.script, old.run, -1.0f, legacy);
				else Quests::FailRun(old.questRun);
			});
		}
		logger::info("start: run {} for {} waits for OStim's thread (load {})", run, script.empty() ? std::string("no script") : script, generation);
		return run;
	}

	void ClearPendingScript(const std::string& a_run)
	{
		std::scoped_lock l(g_requestLock);
		if (a_run.empty() || a_run != g_request.run) return;
		g_request = {};
	}

	// a Papyrus native (VM thread). The request is read before OStim's thread: binding takes the request and then OStim
	// has the thread, so no moment reads as neither.
	int ThreadState(std::int32_t a_thread)
	{
		bool waits = false;
		auto waited = std::chrono::steady_clock::duration::max();
		{
			std::scoped_lock l(g_requestLock);
			if (!g_request.run.empty() && g_request.generation == LoadGeneration() && g_request.since != std::chrono::steady_clock::time_point{}) {
				waits = true;
				waited = std::chrono::steady_clock::now() - g_request.since;
			}
		}
		const bool running = a_thread >= 0 && g_thread && g_thread->IsThreadValid(static_cast<std::uint32_t>(a_thread));
		const bool rebuilding = !running && a_thread >= 0 && g_rebuildThread.load() == a_thread;
		const auto rebuildFor = rebuilding ? std::chrono::steady_clock::now().time_since_epoch() - std::chrono::milliseconds(g_rebuildSinceMs.load())
										   : std::chrono::steady_clock::duration{};
		const auto state = DestinationThreadState(a_thread, running, waits, waited, rebuilding, rebuildFor);
		if (rebuilding)
			logger::info("ThreadState({}): the story's thread is being migrated for a beat ({} ms): {}", a_thread,
				std::chrono::duration_cast<std::chrono::milliseconds>(rebuildFor).count(), state == DestinationThread::kEnded ? "gave up, over" : "still plays");
		return static_cast<int>(state);
	}

	// the page's Play button: a story id; the version that fits this thread's actors (in OStim's slot order) plays
	bool Play(const std::string& a_script, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		if (Scripts::Get(a_script).is_null()) {
			a_err = "no script '" + a_script + "'";
			return false;
		}
		if (Scripts::TestOnly(Scripts::Get(a_script))) {
			a_err = "script '" + a_script + "' is a dev test (OSVTest / OSVCall only)";
			return false;
		}
		const auto pick = Scripts::Choose(a_script, Actors(), false);
		if (!pick.why.empty()) {
			a_err = "script '" + a_script + "' can't play here: " + pick.why;
			return false;
		}
		if (g_script != pick.id) {
			SelectStory(pick.id);
			g_roles = FormIds(pick.roles);
			g_offers = json::array();
			logger::info("thread {} plays script {}", g_threadId.load(), pick.id);
			Push("script bound", true);
		}
		return true;
	}

	namespace
	{
		// "Skyrim.esm|0A1234" -> a placed reference, or null
		RE::TESObjectREFR* RefOf(const std::string& a_ref)
		{
			const auto form = LookupFormRef(a_ref);
			return form ? form->AsReference() : nullptr;
		}
	}

	namespace detail
	{
		void ChainClear()
		{
			const auto seq = g_chain.seq + 1;
			g_chain = {};
			g_chain.seq = seq;
		}
	}

	namespace
	{
		// the next story starts in the running thread (the page begins it from state.script)
		bool ChainBind(const std::string& a_story, const std::string& a_run, const char* a_how)
		{
			const auto pick = Scripts::Choose(a_story, Actors(), false);
			if (!pick.why.empty()) {
				logger::warn("chain: story {} can't play with these actors here ({})", a_story, pick.why);
				return false;
			}
			SelectStory(pick.id, a_run);
			g_roles = FormIds(pick.roles);
			g_offers = json::array();
			logger::info("chain: thread {} plays {} ({})", g_threadId.load(), pick.id, a_how);
			Push("chain", true);
			return true;
		}

		// no furniture near, or the next story can't play: the fallback story where they are, else the scene ends as usual
		void ChainFallback(const std::string& a_why)
		{
			const auto fallback = g_chain.fallback;
			const auto run = g_chain.run;
			ChainClear();
			if (!fallback.empty() && ChainBind(fallback, run, "the fallback")) return;
			logger::info("chain: {}; the scene ends", a_why);
			// Papyrus Debug.Notification (the corner message)
			if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
				const auto args = RE::MakeFunctionArguments(RE::BSFixedString(a_why));
				vm->DispatchStaticCall("Debug", "Notification", args, none);
			}
			std::string err;
			if (!Stop(err)) logger::warn("chain: stop failed: {}", err);
		}

		void ChainArrived(const char* a_how)
		{
			g_chain.wait.clear();
			if (!ChainBind(g_chain.story, g_chain.run, a_how)) ChainFallback("The next story can't play here");
			else ChainClear();
		}
	}

	namespace detail
	{
		// a node change while a chain step waits: arrived when the thread is in the scene it moved to
		void ChainOnNode()
		{
			if (g_chain.wait.empty() || !g_thread) return;
			const auto now = Lower(CurrentScene(g_threadId.load()));
			if (g_chain.wait == "*" || now == Lower(g_chain.wait)) ChainArrived("on the new furniture");
		}
	}

	bool Chain(const std::string& a_script, const std::string& a_beat, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		const auto sc = Scripts::Get(a_script);
		const auto beats = sc.is_object() && sc.contains("beats") && sc["beats"].is_object() ? sc["beats"] : json::object();
		const auto beatId = Scripts::CanonicalBeat(a_script, a_beat);
		const auto beat = beats.contains(beatId) ? beats[beatId] : json();
		const auto then = beat.is_object() && beat.contains("then") && beat["then"].is_object() ? beat["then"] : json();
		if (then.is_null() || !then.value("story", std::string()).size()) {
			a_err = "beat " + a_beat + " of " + a_script + " has no `then`";
			return false;
		}
		ChainClear();
		const auto seq = g_chain.seq;
		const auto id = g_threadId.load();
		g_chain.story = then.value("story", std::string());
		g_chain.run = Scripts::NewRunId();
		g_chain.fallback = then.value("fallback", std::string());
		g_chain.thread = id;
		// the story that ended leaves the thread; the overlay shows no story until the next one starts
		SelectStory({});
		g_roles.clear();
		Push("chain", true);
		const auto pick = Scripts::Choose(g_chain.story, Actors(), false);
		if (!pick.why.empty()) {
			logger::warn("chain: {} -> {}: can't play with these actors ({})", a_script, g_chain.story, pick.why);
			ChainFallback("The next story can't play with them");
			return true;
		}
		// the furniture: then.furniture, else the next version's own setup.furniture; none: they stay where they are
		std::string type = then.value("furniture", std::string());
		if (type.empty())
			if (const auto f = Scripts::Setup(pick.id).value("furniture", json(false)); f.is_object() && f.contains("type") && f["type"].is_string())
				type = f["type"].get<std::string>();
		const auto ref = RefOf(then.value("ref", std::string()));
		const float radius = then.contains("radius") && then["radius"].is_number() ? then["radius"].get<float>() : 1500.0f;
		const auto setup = Scripts::Setup(pick.id);
		const bool undress = setup.contains("undress") && setup["undress"].is_boolean() && setup["undress"].get<bool>();
		const auto start = Scripts::StartScene(pick.id);
		logger::info("chain: {} -> {} ({}){}", a_script, pick.id, type.empty() ? "where they are" : "to a " + type + " within " + std::to_string(static_cast<int>(radius)),
			ref ? " (a given reference first)" : "");
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new StringCallback([seq, id, type](bool a_ok, const std::string& a_res) {
			if (g_chain.seq != seq || !g_active.load() || g_threadId.load() != id) return;   // the scene ended or a game loaded
			if (!a_ok) return ChainFallback("OStimVN.ChainMove failed (is Scripts/OStimVN.pex current?)");
			if (a_res.empty()) return ChainFallback("No " + type + " near: the scene ends here");
			if (a_res == "same") return ChainArrived("where they are");
			// OStim fades out, moves the thread and fades in (about 1.3 s); the node change says it arrived
			g_chain.wait = a_res;
			ChainOnNode();
			std::thread([seq]() {
				std::this_thread::sleep_for(std::chrono::seconds(10));
				SKSE::GetTaskInterface()->AddTask([seq]() {
					if (g_chain.seq == seq && !g_chain.wait.empty()) {
						logger::warn("chain: the thread did not arrive in {} within 10 s; the story starts anyway", g_chain.wait);
						ChainArrived("late");
					}
				});
			}).detach();
		}) };
		const auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(id), RE::BSFixedString(type), static_cast<RE::TESObjectREFR*>(ref), float(radius),
			RE::BSFixedString(start), bool(undress));
		if (!vm || !vm->DispatchStaticCall("OStimVN", "ChainMove", args, cb)) ChainFallback("OStimVN.ChainMove could not be called");
		return true;
	}
}
