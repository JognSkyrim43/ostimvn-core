// Dev tests: managed OStim scenes for development (see README "Test scene").
//
// The console command `OSVTest` (it takes over the unused dev command TestSeenData / tsd) starts the test scene between
// the player and a partner: the actor selected in the console, or Lydia when none is. The scene starts through OStim's
// Papyrus OThreadBuilder, because only the builder can set the thread flags a managed test needs: no furniture, no
// undressing, no auto mode, no post-scene dialogue. Once the thread runs, Scene::State() carries `test`, and the page
// plays that script (tests/packs/ostimvn/osvdev-basic.json, a script pack) with timed reading and ends the scene itself.
// OSVTest exists only with `[Dev] Commands = 1` in OStimVN.ini (off in the player file; tools/stage.ps1 turns it on for
// dev installs). Without it TestSeenData stays the vanilla command. OSVCall is always there (documented for modders).
#include "Settings.h"
#include "View.h"
#include "Camera.h"
#include "Scene.h"
#include "Scripts.h"
#include "Quests.h"
#include "Scenes.h"
#include "Test.h"

#include <charconv>

namespace OSV::Test
{
	namespace
	{
		using Var = RE::BSScript::Variable;
		using Then = std::function<void(const Var&)>;

		constexpr RE::FormID kLydiaRef = 0x000A2C94;   // Skyrim.esm, Lydia's placed reference
		constexpr const char* kCommand = "OSVTest";
		constexpr const char* kShort = "osvtest";
		constexpr const char* kTakeOver = "TestSeenData";   // vanilla dev command, unused in play

		// the test script (a script pack loaded by PackLoader.cpp); it starts in its first beat's scene
		struct Def
		{
			const char* name;
			bool        mixed;   // the scenes have a male and a female slot (base OStim "MF" scenes)
		};
		constexpr Def kTests[] = {
			{ "osvdev-basic", true },
		};

		class Callback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Callback(Then a_then) :
				_then(std::move(a_then)) {}
			void operator()(Var a_result) override
			{
				// the VM calls back from its own update; continue on the game thread's task queue
				SKSE::GetTaskInterface()->AddTask([then = _then, r = a_result]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			Then _then;
		};

		template <class... Args>
		bool Builder(const char* a_fn, Then a_then, Args&&... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return false;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::forward<Args>(a_args)...);
			return vm->DispatchStaticCall("OThreadBuilder", a_fn, args, cb);
		}

		void Say(const std::string& a_msg)
		{
			logger::info("test: {}", a_msg);
			if (const auto con = RE::ConsoleLog::GetSingleton()) con->Print("OSVTest: %s", a_msg.c_str());
		}

		void Fail(const std::string& a_name, const std::string& a_why, const std::string& a_run = {})
		{
			Scene::ClearPendingScript(a_run);
			Say(a_name + " did not start: " + a_why);
		}

		// Create -> SetStartingAnimation -> SetMetadataCSV -> NoFurniture -> NoUndressing -> NoAutoMode -> NoPostDialogue -> Start.
		// Each call waits for the one before (each is its own Papyrus stack, so their order is not otherwise kept).
		void Chain(std::string a_name, std::int32_t a_builder, std::vector<std::string> a_flags, std::string a_run)
		{
			if (!a_flags.empty()) {
				const auto fn = a_flags.front();
				a_flags.erase(a_flags.begin());
				const bool ok = Builder(fn.c_str(), [a_name, a_builder, a_flags, a_run](const Var&) { Chain(a_name, a_builder, a_flags, a_run); },
					std::int32_t{ a_builder });
				if (!ok) Fail(a_name, "OThreadBuilder." + fn + " could not be called", a_run);
				return;
			}
			const bool ok = Builder("Start", [a_name, a_run](const Var& r) {
				const auto thread = r.IsInt() ? r.GetSInt() : -1;
				if (thread < 0) return Fail(a_name, "OStim refused to start the thread", a_run);
				Say(a_name + " started (thread " + std::to_string(thread) + ")");
			},
				std::int32_t{ a_builder });
			if (!ok) Fail(a_name, "OThreadBuilder.Start could not be called", a_run);
		}

		void Launch(std::string name, std::string start, std::string run, RE::ActorHandle a_partner, std::vector<RE::Actor*> actors, int a_try);

		void Start(const Def& a_def, RE::Actor* a_partner)
		{
			const auto player = RE::PlayerCharacter::GetSingleton();
			const std::string name = a_def.name;
			if (!player) return Fail(name, "no player");
			if (!a_partner || a_partner->IsDead()) return Fail(name, "no living partner (select an actor in the console, or have Lydia alive)");
			if (!Scene::Available()) return Fail(name, "the OStim API is not available");
			if (Scene::PlayerThreadRunning()) return Fail(name, "an OStim scene is already running");
			const auto start = Scripts::StartScene(name);
			if (start.empty()) return Fail(name, "no script '" + name + "' with a start scene (is Data/OStimVN/scripts/ostimvn installed?)");

			// base OStim MF scenes: actor 0 is the male slot. With two actors of the same sex the player takes slot 0, which
			// OStim only allows while its "intended sex only" setting is off.
			const auto female = [](RE::Actor* a) { const auto b = a->GetActorBase(); return b && b->GetSex() == RE::SEX::kFemale; };
			if (a_def.mixed && female(player) == female(a_partner) && Scene::IntendedSexOnly())
				return Fail(name, std::string("the test scenes need one male and one female actor, both are ") + (female(player) ? "female" : "male") +
					" and OStim's 'intended sex only' is on (use a save with a male player, e.g. nspdev_ostimvn_cinecam)");
			std::vector<RE::Actor*> actors{ player, a_partner };
			if (female(player) && !female(a_partner)) std::swap(actors[0], actors[1]);
			// OStim drops a start scene the actors don't fulfil and then asks its own questions (who the player plays, add
			// nearby actors): refuse instead, so the test thread never gets a third actor
			if (Scene::FulfilsStart(actors, start) == false) {
				std::swap(actors[0], actors[1]);
				if (Scene::FulfilsStart(actors, start) == false)
					return Fail(name, "OStim says these actors don't fulfil the start scene " + start + " (its actor requirements)");
			}

			if (a_partner->GetPosition().GetDistance(player->GetPosition()) > 600.0f) a_partner->MoveTo(player);

			const auto run = Scene::SetPendingScript(name, {});
			Say(name + ": starting with " + std::string(a_partner->GetDisplayFullName()) + " at " + start);
			Launch(name, start, run, a_partner->GetHandle(), std::move(actors), 0);
		}

		// OStim refuses an actor whose 3D is not loaded (a partner just enabled or moved): wait up to 10 s for it
		void Launch(std::string name, std::string start, std::string run, RE::ActorHandle a_partner, std::vector<RE::Actor*> actors, int a_try)
		{
			const auto partner = a_partner.get();
			if (!partner) return Fail(name, "the partner is gone", run);
			if (!partner->Is3DLoaded()) {
				if (a_try >= 40) return Fail(name, "the partner's 3D did not load within 10 s", run);
				std::thread([=]() {
					std::this_thread::sleep_for(std::chrono::milliseconds(250));
					SKSE::GetTaskInterface()->AddTask([=]() { Launch(name, start, run, a_partner, actors, a_try + 1); });
				}).detach();
				return;
			}
			const bool ok = Builder("Create", [name, start, run](const Var& r) {
				const auto builder = r.IsInt() ? r.GetSInt() : -1;
				if (builder < 0) return Fail(name, "an actor is not eligible for OStim", run);
				const bool ok2 = Builder("SetStartingAnimation", [name, builder, run](const Var&) {
					// the same thread metadata OStimVN.Start sets, plus osv:test: Scene.cpp knows the thread by it
					const bool ok3 = Builder("SetMetadataCSV", [name, builder, run](const Var&) {
						Chain(name, builder, { "NoFurniture", "NoUndressing", "NoAutoMode", "NoPostDialogue" }, run);
					},
						std::int32_t{ builder }, RE::BSFixedString("osv:script=" + name + ",osv:test,ostimnet:ignore,osv:run=" + run));
					if (!ok3) Fail(name, "OThreadBuilder.SetMetadataCSV could not be called", run);
				},
					std::int32_t{ builder }, RE::BSFixedString(start));
				if (!ok2) Fail(name, "OThreadBuilder.SetStartingAnimation could not be called", run);
			},
				std::move(actors));
			if (!ok) Fail(name, "OThreadBuilder.Create could not be called (OStim's scripts missing?)", run);
		}

		bool Exec(const RE::SCRIPT_PARAMETER*, RE::SCRIPT_FUNCTION::ScriptData*, RE::TESObjectREFR* a_thisObj, RE::TESObjectREFR*, RE::Script*,
			RE::ScriptLocals*, double&, std::uint32_t&)
		{
			RE::Actor* partner = a_thisObj ? a_thisObj->As<RE::Actor>() : nullptr;
			if (!partner) {
				const auto sel = RE::Console::GetSelectedRef();
				partner = sel ? sel->As<RE::Actor>() : nullptr;
			}
			if (!partner || partner->IsPlayerRef()) {
				// the default partner: Lydia. Early saves have her disabled until the Jarl's quest; a dev test enables her.
				partner = RE::TESForm::LookupByID<RE::Actor>(kLydiaRef);
				if (partner && partner->IsDisabled()) {
					partner->Enable(false);
					Say("Lydia was disabled in this save: enabled her");
				}
			}
			Start(kTests[0], partner);
			return true;
		}
	}

	namespace
	{
		// OSVCall (takes over the unused dev command TestLocalMap): the Papyrus API from the console, for tests.
		//   OSVCall check <script>       OStimVN.CheckScriptNearby(script)   -> "" or the reason
		//   OSVCall start <script>       OStimVN.StartScriptNearby(script)   -> the thread id or -1
		//     with an actor selected in the console: CheckScript(script, [it]) / StartScriptWith(script, it), for casts
		//     with roles that name no character
		//   OSVCall flag <key> [value]   OStimVN.GetFlag / SetFlag
		//   OSVCall choice <script>      OStimVN.GetLastChoice
		//   OSVCall playing              OStimVN.GetPlayingScript (the version that plays) and its story
		//   OSVCall version <story>      OStimVN.GetScriptVersion: the version of that story that plays now, or ""
		//     a story for the player alone (solo) leaves the selected actor out
		//   check / start may name a `trigger: "test"` script (osvdev-basic, tests/packs: ids start with "osvdev-"): OSVCall allows them for 10 s
		//   OSVCall setup <story>        dev commands only: the hour, other quests' stages, flags, place and cast the story's gate
		//     needs (Quests::Setup), then the story through the quest start that plays it; refused with every reason
		//   OSVCall next                 the page: Next, as the player's click on the last line (the Director's next beat)
		//   OSVCall choose <i>           the page: pick choice i (0-based) of the current beat
		//     both send the page a {type: "debug"} event; the page logs what it did ("page: debug: ...")
		constexpr const char* kCall = "OSVCall";
		constexpr const char* kCallTakeOver = "TestLocalMap";
		RE::SCRIPT_PARAMETER  kCallParams[3] = { { "op", RE::SCRIPT_PARAM_TYPE::kChar, true }, { "arg", RE::SCRIPT_PARAM_TYPE::kChar, true },
			 { "value", RE::SCRIPT_PARAM_TYPE::kChar, true } };

		// a story for the player alone: each of its versions has one actor (a one-slot pairing, else a one-actor start
		// scene). OSVCall check / start then leave out the actor selected in the console, which it can't take ("actors")
		bool Solo(const std::string& a_id)
		{
			if (Scripts::IsWatch(a_id)) return false;
			const auto self = Scripts::Get(a_id);
			if (!self.is_object()) return false;
			const auto ids = self.contains("versionOf") ? std::vector<std::string>{ a_id } : Scripts::Versions(a_id);
			if (ids.empty()) return false;
			for (const auto& id : ids) {
				const auto sc = Scripts::Get(id);
				const auto p = sc.is_object() && sc.contains("pairing") ? sc["pairing"] : json();
				std::size_t n = p.is_string() ? p.get<std::string>().size() : p.is_array() ? p.size() : 0;
				if (!n && sc.is_object())
					if (const auto types = Scenes::SlotTypes(Scripts::StartScene(id))) n = types->size();
				if (n != 1) return false;
			}
			return true;
		}

		void Print(const std::string& a_msg)
		{
			logger::info("OSVCall: {}", a_msg);
			if (const auto con = RE::ConsoleLog::GetSingleton()) con->Print("OSVCall: %s", a_msg.c_str());
		}

		bool ValidTicket(const std::string& a_ticket)
		{
			return !a_ticket.empty() && a_ticket.size() <= 64 &&
				a_ticket.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_-") == std::string::npos;
		}

		void PrintTestResult(const std::string& a_ticket, const json& a_result)
		{
			const auto msg = "test " + a_ticket + " " + a_result.dump();
			// The log is the complete record, including when dialogue is too long for the console's print buffer.
			logger::info("OSVCall: {}", msg);
			if (const auto con = RE::ConsoleLog::GetSingleton()) {
				if (msg.size() < 500) con->Print("OSVCall: %s", msg.c_str());
				else con->Print("OSVCall: test %s: result in OStimVN.log", a_ticket.c_str());
			}
		}

		void Automation(const std::string& a_op, const std::string& a_arg, const std::string& a_ticket)
		{
			const auto ticket = a_ticket.empty() ? std::string("console") : a_ticket;
			if (!ValidTicket(ticket)) return Print("test ticket must use 1 to 64 letters, digits, underscores or hyphens");
			const auto fail = [&](const char* a_reason) {
				PrintTestResult(ticket, { { "ok", false }, { "reason", a_reason } });
			};
			if (!GetSettings().devCommands) return fail("dev-commands-disabled");
			if (a_op == "refusal") {
				std::string text;
				if (a_arg == "short") text = "OStim VN test refusal: Not now.";
				else if (a_arg == "long") text = "OStim VN test refusal: We can't meet right now. Come back after the hall has emptied, and I'll tell you where to find me.";
				else return fail("unknown-refusal-fixture");
				if (!Quests::QueueTestRefusal(text)) return fail("game-loading");
				return PrintTestResult(ticket, { { "ok", true }, { "queued", true }, { "fixture", a_arg }, { "text", text } });
			}
			json data{ { "op", a_op }, { "ticket", ticket } };
			if (a_op == "vn-choose") {
				int index{};
				const auto [end, error] = std::from_chars(a_arg.data(), a_arg.data() + a_arg.size(), index);
				if (error != std::errc{} || end != a_arg.data() + a_arg.size() || index < 0) return fail("invalid-choice-index");
				data["index"] = index;
			}
			if (!Scene::Active() || !View::Shown()) return fail("overlay-unavailable");
			data["epoch"] = Scene::Epoch();
			View::Send(json{ { "type", "vn-test" }, { "data", data } }.dump());
		}

		template <class... Args>
		void CallPapyrus(const char* a_fn, const std::string& a_arg, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return Print("no Papyrus VM");
			const std::string fn = a_fn;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback([fn, a_arg](const Var& r) {
				std::string v = r.IsString() ? "\"" + std::string(r.GetString()) + "\"" : r.IsInt() ? std::to_string(r.GetSInt()) : r.IsBool() ? (r.GetBool() ? "true" : "false") : "(none)";
				Print(fn + "(" + a_arg + ") = " + v);
				// OSVCall check: the detail of a "sexes" / "requirements" answer (a start's refusal prints its own)
				if (r.IsString() && fn.starts_with("CheckScript")) Scripts::ReportRefusal(a_arg, std::string(r.GetString()), true);
			}) };
			const auto args = RE::MakeFunctionArguments(RE::BSFixedString(a_arg), std::move(a_args)...);
			if (!vm->DispatchStaticCall("OStimVN", a_fn, args, cb)) Print(fn + ": could not call it (is OStimVN.pex installed?)");
		}

		bool ExecCall(const RE::SCRIPT_PARAMETER*, RE::SCRIPT_FUNCTION::ScriptData*, RE::TESObjectREFR*, RE::TESObjectREFR*, RE::Script* a_script,
			RE::ScriptLocals*, double&, std::uint32_t&)
		{
			std::vector<std::string> w;
			{
				std::istringstream in(a_script ? a_script->GetCommand() : std::string());
				for (std::string s; in >> s;) {
					std::erase(s, '"');
					w.push_back(s);
				}
			}
			const auto at = [&](std::size_t i) { return i < w.size() ? w[i] : std::string(); };
			const auto op = at(1), value = at(3);
			if (op == "vn-state" || op == "vn-next" || op == "vn-choose" || op == "refusal") {
				const bool hasArg = op == "vn-choose" || op == "refusal";
				Automation(op, hasArg ? at(2) : std::string(), hasArg ? value : at(2));
				return true;
			}
			if (op == "setup") {
				// OSVCall setup <story>: the game in the state the story's gate needs, then the story (dev commands only)
				if (!GetSettings().devCommands) Print("setup: off ([Dev] Commands = 1 in OStimVN.ini turns it on)");
				else if (at(2).empty()) Print("usage: OSVCall setup <story>");
				else Quests::Setup(at(2), [](const std::string& m) { Print(m); });
				return true;
			}
			const auto arg = op == "check" || op == "start" || op == "watch" || op == "choice" || op == "version" ? Scripts::CanonicalId(at(2)) : at(2);
			const auto selRef = RE::Console::GetSelectedRef();
			const auto sel = selRef ? selRef->As<RE::Actor>() : nullptr;
			const bool with = sel && !sel->IsPlayerRef() && !((op == "check" || op == "start") && Solo(arg));
			if (op == "check" || op == "start" || op == "watch") Scripts::AllowTest();   // dev tests: `trigger: "test"` scripts may start
			if (op == "watch") {
				// OSVTest watch <script>: a watch story with its cast found near (Lydia + Aela in osvdev-watch): OStimVN.StartWatchNearby
				CallPapyrus("StartWatchNearby", arg, 2000.0f);
			} else if (op == "camera") {
				// the watch camera now: "cinematic" (Cinematic OStim Camera films), "ostim" (OStim's scene camera), or "none"
				Print(std::string("watching: ") + (Scene::Watching() ? "yes" : "no") + ", camera: " + Camera::WatchState());
				logger::info("OSVTest camera: watching {}, watch camera {}", Scene::Watching(), Camera::WatchState());
			} else if (op == "swapfail") {
				// OSVCall swapfail 2|4|6: the next swap fails at that step (2 the seat, 4 the main scene, 6 the leaver's seat)
				const auto step = std::atoi(at(2).c_str());
				Scene::SwapForceFail(step);
				Print(step == 2 || step == 4 || step == 6 ? "the next swap fails at step " + at(2) : std::string("usage: OSVCall swapfail 2|4|6"));
			} else if (op == "focus") {
				// OSVCall focus main|seat: the player's focus switch in a seated watch (the page's button / key), for headless tests
				std::string err;
				if (Scene::Focus(at(2), "player", err)) Print("focus: " + at(2));
				else Print("focus: " + err + " (usage: OSVCall focus main|seat, during a seated watch)");
			} else
			if (op == "check" && with) CallPapyrus("CheckScript", arg, std::vector<RE::Actor*>{ sel });
			else if (op == "start" && with) CallPapyrus("StartScriptWith", arg, static_cast<RE::Actor*>(sel), static_cast<RE::Actor*>(nullptr),
				static_cast<RE::Actor*>(nullptr), static_cast<RE::Actor*>(nullptr));
			else if (op == "check") CallPapyrus("CheckScriptNearby", arg, 2000.0f);
			else if (op == "start") CallPapyrus("StartScriptNearby", arg, 2000.0f);
			else if (op == "flag" && !value.empty()) {
				Scripts::SetFlag(arg, std::atoi(value.c_str()));
				Print("flag " + arg + " = " + value);
			} else if (op == "flag") Print("flag " + arg + " = " + std::to_string(Scripts::GetFlag(arg)));
			else if (op == "choice") Print("last choice in " + arg + ": '" + Scripts::LastChoice(arg) + "'");
			else if (op == "playing") {
				const auto cur = Scene::Active() ? Scene::CurrentScript() : std::string();
				Print("playing: '" + cur + "'" + (cur.empty() ? std::string() : " (story '" + Scripts::Story(cur) + "')"));
			} else if (op == "version") CallPapyrus("GetScriptVersion", arg);
			else if (op == "next" || (op == "choose" && !arg.empty() && std::ranges::all_of(arg, [](unsigned char c) { return std::isdigit(c); }))) {
				if (!View::Shown()) Print(op + ": the overlay is not showing (no OStim scene?); sent anyway");
				json data{ { "op", op } };
				if (op == "choose") data["index"] = std::atoi(arg.c_str());
				View::Send(json{ { "type", "debug" }, { "data", data } }.dump());
				Print(op + (op == "choose" ? " " + arg : std::string()) + ": sent to the page");
			} else {
				Print("usage: OSVCall check|start <script> | flag <key> [value] | choice <script> | playing | version <story> | next | choose <i>");
				if (GetSettings().devCommands) Print("dev: OSVCall setup <story> | vn-state | vn-next | vn-choose <i> | refusal <short|long> (optional ticket last)");
			}
			return true;
		}
	}

	void PageResult(const json& a_args)
	{
		const auto ticket = a_args.value("ticket", std::string());
		const auto result = a_args.find("result");
		if (ValidTicket(ticket) && result != a_args.end() && result->is_object()) PrintTestResult(ticket, *result);
	}

	void Register()
	{
		if (const auto call = RE::SCRIPT_FUNCTION::LocateConsoleCommand(kCallTakeOver)) {
			call->functionName = kCall;
			call->shortName = "";
			call->helpString = "OStim VN: call the Papyrus API (dev tests)";
			call->referenceFunction = false;
			call->numParams = 3;
			call->params = kCallParams;
			call->executeFunction = &ExecCall;
			call->conditionFunction = nullptr;
			logger::info("console command {} registered (takes over {})", kCall, kCallTakeOver);
		} else {
			logger::warn("console command {} not found: {} is not available", kCallTakeOver, kCall);
		}

		if (!GetSettings().devCommands) {
			logger::info("console command {} is off ([Dev] Commands = 1 in OStimVN.ini turns it on)", kCommand);
			return;
		}
		const auto cmd = RE::SCRIPT_FUNCTION::LocateConsoleCommand(kTakeOver);
		if (!cmd) {
			logger::warn("console command {} not found: {} is not available", kTakeOver, kCommand);
			return;
		}
		cmd->functionName = kCommand;
		cmd->shortName = kShort;
		cmd->helpString = "OStim VN: start the test scene with the selected actor (default: Lydia)";
		cmd->referenceFunction = false;
		cmd->numParams = 0;
		cmd->params = nullptr;
		cmd->executeFunction = &Exec;
		cmd->conditionFunction = nullptr;
		logger::info("console command {} registered (takes over {})", kCommand, kTakeOver);
	}
}
