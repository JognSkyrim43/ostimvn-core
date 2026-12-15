#include "ReplayRules.h"

#include <map>
#include <string>
#include <string_view>

// A replay must look like the first play without changing story state: only effect-argument flags reach the saved
// flags, the replay's own choices steer its own routes through its overlay, and page events become OSV_Replay* events,
// never the story events quests and rewards listen to.
int main()
{
	using namespace OSV::ReplayRules;
	using nlohmann::json;

	// effect arguments: a dot-separated part that is "fx", any case, anywhere in the name
	for (const auto key : { "osvg.fx.actor", "osvg.fx.spectacles", "osvg.fx.body.preset", "fx.anchor", "mymod.FX", "fx" })
		if (!IsEffectArgument(key)) return 1;
	// story state: everything else, including names that merely contain the letters
	for (const auto key : { "osvg.col.r1.done.05", "osvg.col.r1.mira.started", "lydia.trust", "osvg.fxactor", "effects.on",
			 "mymod.fx_ward", "affix.x", "", "." })
		if (IsEffectArgument(key)) return 2;

	const auto sets = json::parse(R"({"osvg.fx.actor": 2, "osvg.col.r1.done.05": 1, "lydia.trust": "+1", "osvg.fx.shader": 3})");
	const auto kept = EffectArguments(sets);
	if (kept != json::parse(R"({"osvg.fx.actor": 2, "osvg.fx.shader": 3})")) return 3;
	if (!EffectArguments(json()).empty() || !EffectArguments(json::array({ "osvg.fx.actor" })).empty()) return 4;

	// page events: beat / back / end go out as replay events; a choice, the start and a watch's endbeat send nothing
	if (ForPageEvent("beat") != Send::Beat || ForPageEvent("back") != Send::Back || ForPageEvent("end") != Send::End) return 5;
	for (const auto kind : { "choice", "start", "endbeat", "", "unknown" })
		if (ForPageEvent(kind) != Send::None) return 6;
	for (const auto send : { Send::Beat, Send::Back, Send::End }) {
		const std::string_view name = EventName(send);
		if (name.substr(0, 10) != "OSV_Replay") return 7;   // never OSV_Beat, OSV_Back, OSV_Choice or OSV_ScriptEnd
	}
	if (std::string_view(EventName(Send::None)) != "" || std::string_view(kStartEvent) != "OSV_ReplayStart") return 8;

	// Playtest AE (College 09): the first run took Glow dust (ampoule 0); the replay picks Void salts, whose choice sets
	// ampoule 1, and the later beats branch on it. The replay must play the salts route; the saved flag stays 0.
	{
		std::map<std::string, std::int32_t> saved{ { "osvg.col.r1.ampoule", 0 }, { "osvg.col.r1.done.09", 1 }, { "osvg.col.r1.trust", 2 } };
		const auto readSaved = [&](const std::string& k) { return saved.contains(k) ? saved.at(k) : 0; };
		const auto applySaved = [&](const json& a_fx) {   // Scripts::ApplySets on the saved flags, for the fx part only
			auto before = json::object();
			for (const auto& [k, v] : a_fx.items()) {
				before[k] = readSaved(k);
				saved[k] = *SetValue(v, readSaved(k));
			}
			return before;
		};
		FlagOverlay overlay;
		const auto choice = json::parse(R"({"OSVG.col.r1.Ampoule": 1, "osvg.col.r1.trust": "+1", "osvg.fx.actor": 2})");
		const auto before = ApplyReplaySets(choice, overlay, applySaved, readSaved);
		// the branch condition {"flags": {"osvg.col.r1.ampoule": "1"}} reads through the overlay (any letter case)
		if (overlay.Read("osvg.col.r1.ampoule", readSaved) != 1 || overlay.Read("osvg.col.r1.trust", readSaved) != 3) return 9;
		if (overlay.Read("osvg.col.r1.done.09", readSaved) != 1) return 10;   // unset in the replay: the saved value
		// the saved story flags keep the first run's values; the effect argument reaches them for the Papyrus effect
		if (saved.at("osvg.col.r1.ampoule") != 0 || saved.at("osvg.col.r1.trust") != 2 || saved.at("osvg.fx.actor") != 2) return 11;
		if (before != json::parse(R"({"OSVG.col.r1.Ampoule": 0, "osvg.col.r1.trust": 2, "osvg.fx.actor": 0})")) return 12;
		// Back sends the before values as sets: the replay's route condition sees Glow dust again, the saved flags untouched
		ApplyReplaySets(json::parse(R"({"OSVG.col.r1.Ampoule": 0, "osvg.col.r1.trust": 2})"), overlay, applySaved, readSaved);
		if (overlay.Read("osvg.col.r1.ampoule", readSaved) != 0 || saved.at("osvg.col.r1.trust") != 2) return 13;
		ApplyReplaySets(choice, overlay, applySaved, readSaved);
		overlay.Clear();   // the replay ended: nothing of it is left
		if (overlay.Read("osvg.col.r1.ampoule", readSaved) != 0 || overlay.Read("osvg.col.r1.trust", readSaved) != 2) return 14;
	}
	return 0;
}
