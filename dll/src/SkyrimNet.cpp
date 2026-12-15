// SkyrimNet (optional): when a story run ends, every NPC in its cast gets a short memory of what happened, through
// SkyrimNet's Papyrus API (SkyrimNetApi.RegisterPersistentEvent(content, originator, target): stored in the NPC's
// memory, no reaction at once). OStim VN has no SkyrimNet master and no compile-time SkyrimNet script: the call goes
// through the VM by name, and only when SkyrimNet.dll is loaded and its SkyrimNetApi script is there. The text comes
// from the story (Memory.h, docs/reference.md "Memory for SkyrimNet").
// Nothing is sent while SkyrimNet's Global AI is off (its master toggle, read before each send from its config file
// SkyrimNet.yaml and from SkyrimNetApi.GetConfigBool("game", "general.globalAIEnabled"): either one saying off is
// enough) or in an automated playtest ([Dev] Testing / OSTIMVN_TESTING=1). SkyrimNet registers SkyrimNet.yaml under the
// config name "game"; the name "SkyrimNet" (0.16's first try) is unknown to it and always returned the default true,
// so the T and U playtests' memories landed in the player's own SkyrimNet database with the AI off.
#include "Settings.h"
#include "SkyrimNet.h"
#include "Scripts.h"
#include "Memory.h"

#include <fstream>
#include <sstream>

namespace OSV::SkyrimNet
{
	namespace
	{
		constexpr const char* kClass = "SkyrimNetApi";
		constexpr const char* kFunction = "RegisterPersistentEvent";

		enum class Found : int { Unknown, Absent, Present };
		std::atomic<Found> g_found{ Found::Unknown };
		std::atomic<bool>  g_toldFailure{ false };
		Memory::OncePerRun g_sent;   // game thread

		Found Probe(bool a_final)
		{
			if (!GetModuleHandleW(L"SkyrimNet.dll")) return Found::Absent;
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return Found::Unknown;
			if (vm->TypeIsValid(kClass)) return Found::Present;
			// TypeIsValid loads the script when it can; before a game has loaded, try again at the first use
			return a_final ? Found::Absent : Found::Unknown;
		}

		Found Detect(bool a_final)
		{
			auto found = g_found.load();
			if (found != Found::Unknown) return found;
			found = Probe(a_final);
			if (found == Found::Unknown) return found;
			g_found = found;
			if (found == Found::Present)
				logger::info("skyrimnet: found (SkyrimNet.dll and {}): finished stories send a memory to the cast", kClass);
			else if (GetModuleHandleW(L"SkyrimNet.dll"))
				logger::warn("skyrimnet: SkyrimNet.dll is loaded but the Papyrus script {} is not (Scripts/{}.pex missing?): no story memories", kClass, kClass);
			else
				logger::info("skyrimnet: not installed: no story memories");
			return found;
		}

		void Notify(const std::string& a_text)
		{
			SKSE::GetTaskInterface()->AddTask([a_text]() {
				if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
					const auto args = RE::MakeFunctionArguments(RE::BSFixedString(a_text));
					vm->DispatchStaticCall("Debug", "Notification", args, none);
				}
			});
		}

		void Failed(const std::string& a_what)
		{
			logger::error("skyrimnet: {}", a_what);
			if (!g_toldFailure.exchange(true)) Notify("OStim VN: SkyrimNet did not take a story memory (see OStimVN.log).");
		}

		// RegisterPersistentEvent returns 0 on success, 1 on failure; None when the call did not run (an unbound native)
		class ResultCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit ResultCallback(std::string a_what) : _what(std::move(a_what)) {}

			void operator()(RE::BSScript::Variable a_result) override
			{
				if (a_result.IsInt() && a_result.GetSInt() == 0) logger::info("skyrimnet: {}: ok", _what);
				else if (a_result.IsInt()) Failed(_what + ": SkyrimNet returned " + std::to_string(a_result.GetSInt()) + " (failure)");
				else Failed(_what + ": the call returned no result (SkyrimNet's native function is not bound?)");
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::string _what;
		};

		// an automated playtest: [Dev] Testing = 1, or the environment variable OSTIMVN_TESTING=1
		bool Testing()
		{
			if (GetSettings().devTesting) return true;
			char   buf[8]{};
			const auto n = GetEnvironmentVariableA("OSTIMVN_TESTING", buf, sizeof(buf));
			return n > 0 && n < sizeof(buf) && buf[0] != '0';
		}

		// SkyrimNet's Global AI switch, read through its own API (a_then(true) when it can't be read: the old behaviour)
		class BoolCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit BoolCallback(std::function<void(bool)> a_then) : _then(std::move(a_then)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				const bool on = a_result.IsBool() ? a_result.GetBool() : true;
				SKSE::GetTaskInterface()->AddTask([then = _then, on]() { then(on); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(bool)> _then;
		};

		// the switch as SkyrimNet's config file has it (the mod manager's virtual Data folder); nullopt when unreadable
		std::optional<bool> GlobalAiInFile()
		{
			std::ifstream in("Data/SKSE/Plugins/SkyrimNet/config/SkyrimNet.yaml", std::ios::binary);
			if (!in) return std::nullopt;
			std::ostringstream text;
			text << in.rdbuf();
			return Memory::GlobalAiFromYaml(text.str());
		}

		// a_then(false) when the file or the API says the Global AI is off; the API is asked only when the file says on
		void IfGlobalAiOn(std::function<void(bool)> a_then)
		{
			const auto file = GlobalAiInFile();
			if (file == false) {
				a_then(false);
				return;
			}
			if (!file) logger::warn("skyrimnet: SkyrimNet.yaml has no general.globalAIEnabled: asking SkyrimNet's API only");
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new BoolCallback(a_then) };
			// "game" is SkyrimNet's name for SkyrimNet.yaml (an unknown name silently returns the default); the API also sees
			// a toggle by hotkey that SkyrimNet has not written to the file yet
			const auto args = RE::MakeFunctionArguments(RE::BSFixedString("game"), RE::BSFixedString("general.globalAIEnabled"), true);
			if (!vm || !vm->DispatchStaticCall(kClass, "GetConfigBool", args, cb)) a_then(true);
		}

		std::string Name(RE::Actor* a_actor)
		{
			if (!a_actor) return {};
			const char* n = a_actor->GetDisplayFullName();
			return n && *n ? std::string(n) : std::string();
		}

		std::string Place(RE::PlayerCharacter* a_pc)
		{
			const auto cell = a_pc ? a_pc->GetParentCell() : nullptr;
			if (cell && cell->IsInteriorCell()) {
				if (const char* n = cell->GetFullName(); n && *n) return n;
			}
			if (const auto loc = a_pc ? a_pc->GetCurrentLocation() : nullptr) {
				if (const char* n = loc->GetFullName(); n && *n) return n;
			}
			if (const auto ws = a_pc ? a_pc->GetWorldspace() : nullptr) {
				if (const char* n = ws->GetFullName(); n && *n) return n;
			}
			return {};
		}
	}

	void Init() { Detect(false); }

	bool Present() { return Detect(true) == Found::Present; }

	void StoryFinished(const Ending& a_end)
	{
		const auto& s = GetSettings();
		const auto pc = RE::PlayerCharacter::GetSingleton();
		const auto script = Scripts::Get(a_end.script);
		const bool testOnly = script.is_object() && Scripts::TestOnly(script);

		// the cast in OStim's order; the NPCs remember, the player is the target
		std::vector<RE::Actor*> npcs;
		for (const auto a : a_end.cast)
			if (a && a != pc && std::ranges::find(npcs, a) == npcs.end()) npcs.push_back(a);

		// the guard first: a run reports at most once, whatever the outcome (Replay plays the same run again)
		const auto key = !a_end.run.empty() ? a_end.run : a_end.script + "#" + std::to_string(a_end.epoch);
		const bool skyrimNet = s.skyrimNetMemory && !testOnly && !npcs.empty() ? Present() : g_found.load() == Found::Present;
		const auto picked = Memory::Pick(script, a_end.beat, a_end.completed, a_end.failed);
		const auto plan = Memory::Decide(skyrimNet, s.skyrimNetMemory, s.skyrimNetAuto, testOnly, npcs.size(), picked,
			a_end.completed && !a_end.failed);
		if (!plan.send) {
			if (skyrimNet || plan.why != "SkyrimNet is not installed")
				logger::info("skyrimnet: story {} (run {}): no memory: {}", a_end.script, a_end.run, plan.why);
			return;
		}
		if (Testing()) {
			logger::info("skyrimnet: story {} (run {}): no memory: an automated playtest ([Dev] Testing / OSTIMVN_TESTING)", a_end.script, a_end.run);
			return;
		}
		if (!g_sent.First(key)) {
			logger::info("skyrimnet: story {} (run {}): its memory was sent already", a_end.script, a_end.run);
			return;
		}

		// names: {player}, {partner}, {partner2}, {partners}, {<role>}
		const auto playerName = [&]() { auto n = Name(pc); return n.empty() ? std::string("the player") : n; }();
		// an NPC's name: its role's display name (cast.<role>.name) when the story gives one, else the game name
		const auto npcName = [&](RE::Actor* a_actor) {
			for (const auto& [role, actor] : a_end.roles)
				if (a_actor && actor == a_actor && actor != pc)
					if (auto n = Memory::CastName(script, role); !n.empty()) return n;
			return Name(a_actor);
		};
		std::vector<std::string> npcNames;
		for (const auto a : npcs) {
			auto n = npcName(a);
			npcNames.push_back(n.empty() ? std::string("someone") : n);
		}
		std::string text;
		if (plan.autoLine) {
			const auto cal = RE::Calendar::GetSingleton();
			const auto title = Memory::PickText(script.value("title", json()), script.value("language", std::string("en")));
			text = Memory::AutoLine(playerName, npcNames, Scripts::IsWatch(a_end.script), Memory::TimeOfDay(cal ? cal->GetHour() : 20.0f),
				Place(pc), title);
		} else {
			text = Memory::Fill(plan.text, [&](const std::string& a_key) -> std::optional<std::string> {
				if (a_key == "player") return playerName;
				if (a_key == "partners") return Memory::JoinNames(npcNames);
				if (a_key.starts_with("partner")) {
					const auto digits = a_key.substr(7);
					std::size_t n = 1;
					if (!digits.empty()) {
						if (!std::ranges::all_of(digits, [](unsigned char c) { return std::isdigit(c); })) return std::nullopt;
						n = static_cast<std::size_t>(std::stoul(digits));
					}
					return n >= 1 && n <= npcNames.size() ? npcNames[n - 1] : std::string("them");
				}
				if (const auto it = a_end.roles.find(a_key); it != a_end.roles.end()) {
					if (auto n = it->second == pc ? Name(it->second) : npcName(it->second); !n.empty()) return n;
					return std::string("someone");
				}
				return std::nullopt;
			});
		}
		text = Memory::Clean(text);
		if (text.empty()) {
			logger::info("skyrimnet: story {} (run {}): no memory: the text is empty after filling in", a_end.script, a_end.run);
			return;
		}

		const char* from = plan.autoLine ? "auto summary" : picked.from == Memory::From::Beat ? "end beat's memory" :
		                   picked.from == Memory::From::Interrupted ? "memoryInterrupted" : "story's memory";
		std::vector<RE::ActorHandle> handles;
		for (const auto npc : npcs) handles.push_back(npc->GetHandle());
		IfGlobalAiOn([handles, text, from = std::string(from), script = a_end.script, run = a_end.run, beat = a_end.beat](bool a_on) {
			if (!a_on) {
				logger::info("skyrimnet: story {} (run {}): no memory: SkyrimNet's Global AI is off", script, run);
				return;
			}
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			std::size_t sent = 0;
			for (const auto& h : handles) {
				const auto ptr = h.get();
				const auto npc = ptr.get();
				if (!npc) continue;
				const auto what = fmt::format("story {} (run {}{}), {} ({:08X}): {}, length {}", script, run,
					beat.empty() ? std::string() : ", beat " + beat, Name(npc), npc->GetFormID(), from, text.size());
				if (!vm) {
					Failed(what + ": no Papyrus VM");
					continue;
				}
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new ResultCallback(what) };
				const auto args = RE::MakeFunctionArguments(RE::BSFixedString(text), static_cast<RE::Actor*>(npc), static_cast<RE::Actor*>(pc));
				if (!vm->DispatchStaticCall(kClass, kFunction, args, cb)) Failed(what + ": the VM refused the call " + kClass + "." + kFunction);
				else {
					logger::debug("skyrimnet: sent {}: {}", what, text);
					++sent;
				}
			}
			logger::info("skyrimnet: story {} (run {}): memory for {} NPC(s): {}", script, run, sent, text);
		});
	}
}
