#include "ReplayRules.h"

#include <string_view>

// A replay must look like the first play without changing story state: only effect-argument flags are applied, and
// page events become OSV_Replay* events, never the story events quests and rewards listen to.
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
	return 0;
}
