#pragma once

#include <cctype>
#include <string_view>
#include <nlohmann/json.hpp>

// What a replay (a rehearsal of a finished story in the same thread, docs/api.md section 5) repeats and what it skips,
// per page event and per flag. A replay looks like the first play; it changes no story state.
//  - Beat and Back: OSV_ReplayBeat / OSV_ReplayBack, never OSV_Beat / OSV_Back. A story mod's effects (wards, overlays,
//    shaders, invisibility) listen to the replay events; its quest logic (stages, rewards, journal, races) listens only
//    to the story events, so nothing there runs twice.
//  - Choice: nothing (no OSV_Choice, no last-choice write). A choice is story state.
//  - End: OSV_ReplayEnd (1 = the replay reached its end, 0 = it stopped early); no OSV_ScriptEnd, no onEnd, no quest.
//  - Start: OSV_ReplayStart, sent by the DLL once the thread is back at the opening (listeners reset their effects).
//  - Sets: only effect arguments. A flag is one when a dot-separated part of its name is "fx" ("mymod.fx.actor",
//    "fx.anchor"): it tells the next beat's effect whom to hit and is read with that beat. Every other flag keeps the
//    value the first run left.
namespace OSV::ReplayRules
{
	inline bool IsEffectArgument(std::string_view a_key)
	{
		std::size_t start = 0;
		while (start <= a_key.size()) {
			auto end = a_key.find('.', start);
			if (end == std::string_view::npos) end = a_key.size();
			const auto part = a_key.substr(start, end - start);
			if (part.size() == 2 && std::tolower(static_cast<unsigned char>(part[0])) == 'f' &&
				std::tolower(static_cast<unsigned char>(part[1])) == 'x')
				return true;
			start = end + 1;
		}
		return false;
	}

	// the sets a replay applies: the effect arguments of a_sets (an object), in their order
	inline nlohmann::json EffectArguments(const nlohmann::json& a_sets)
	{
		auto out = nlohmann::json::object();
		if (!a_sets.is_object()) return out;
		for (const auto& [k, v] : a_sets.items())
			if (IsEffectArgument(k)) out[k] = v;
		return out;
	}

	enum class Send { None, Beat, Back, End };

	// what a page event ({kind}) sends during a replay
	constexpr Send ForPageEvent(std::string_view a_kind)
	{
		if (a_kind == "beat") return Send::Beat;
		if (a_kind == "back") return Send::Back;
		if (a_kind == "end") return Send::End;
		return Send::None;   // start (the DLL sends OSV_ReplayStart itself), choice, endbeat (watch stories only)
	}

	constexpr const char* EventName(Send a_send)
	{
		switch (a_send) {
		case Send::Beat: return "OSV_ReplayBeat";
		case Send::Back: return "OSV_ReplayBack";
		case Send::End: return "OSV_ReplayEnd";
		default: return "";
		}
	}

	inline constexpr const char* kStartEvent = "OSV_ReplayStart";
}
