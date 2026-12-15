#pragma once

#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

#include "IdIndex.h"

// What a replay (a rehearsal of a finished story in the same thread, docs/api.md section 5) repeats and what it skips,
// per page event and per flag. A replay looks like the first play; it changes no story state.
//  - Beat and Back: OSV_ReplayBeat / OSV_ReplayBack, never OSV_Beat / OSV_Back. A story mod's effects (wards, overlays,
//    shaders, invisibility) listen to the replay events; its quest logic (stages, rewards, journal, races) listens only
//    to the story events, so nothing there runs twice.
//  - Choice: nothing (no OSV_Choice, no last-choice write). A choice is story state.
//  - End: OSV_ReplayEnd (1 = the replay reached its end, 0 = it stopped early); no OSV_ScriptEnd, no onEnd, no quest.
//  - Start: OSV_ReplayStart, sent by the DLL once the thread is back at the opening (listeners reset their effects).
//  - Sets: effect arguments go to the saved flags. A flag is one when a dot-separated part of its name is "fx"
//    ("mymod.fx.actor", "fx.anchor"): it tells the next beat's effect whom to hit, and the story mod's Papyrus reads it
//    with that beat. Every other flag a replay's beat or choice sets goes to the replay's own FlagOverlay: the replay's
//    conditions (requires on lines, choices and routes) read it first, so its own choices steer its own routes, and
//    the saved flags keep the first run's values. The overlay is dropped when the replay ends or stops. Papyrus
//    OStimVN.GetFlag reads the saved flags only.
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

	// the story flags of a_sets (an object): every key that isn't an effect argument, in their order
	inline nlohmann::json StoryFlags(const nlohmann::json& a_sets)
	{
		auto out = nlohmann::json::object();
		if (!a_sets.is_object()) return out;
		for (const auto& [k, v] : a_sets.items())
			if (!IsEffectArgument(k)) out[k] = v;
		return out;
	}

	// a `sets` value against the flag's current one: 3 or "3" sets 3, "+1" / "-2" add; nullopt when it is no number
	inline std::optional<std::int32_t> SetValue(const nlohmann::json& a_value, std::int32_t a_old)
	{
		if (a_value.is_number_integer()) return a_value.get<std::int32_t>();
		if (!a_value.is_string()) return std::nullopt;
		const auto& text = a_value.get_ref<const std::string&>();
		try {
			const auto n = std::stoi(text);
			return (text.front() == '+' || text.front() == '-') ? a_old + n : n;
		} catch (...) {
			return std::nullopt;
		}
	}

	// A replay's own story flags: what its beats and choices set, over the saved flags (keys folded like the co-save's)
	class FlagOverlay
	{
	public:
		// the value a replay's condition sees: the replay's own, else the saved one (a_saved(folded key))
		template <class Saved>
		std::int32_t Read(std::string_view a_key, Saved&& a_saved) const
		{
			const auto key = FoldId(a_key);
			const auto it = _flags.find(key);
			return it != _flags.end() ? it->second : a_saved(key);
		}

		// apply sets to the overlay only; returns {key: the value the replay saw before} as Scripts::ApplySets does
		template <class Saved>
		nlohmann::json Apply(const nlohmann::json& a_sets, Saved&& a_saved)
		{
			auto before = nlohmann::json::object();
			if (!a_sets.is_object()) return before;
			std::set<std::string> touched;
			for (const auto& [k, v] : a_sets.items()) {
				const auto old = Read(k, a_saved);
				const auto value = SetValue(v, old);
				if (!value) continue;
				const auto key = FoldId(k);
				if (touched.insert(key).second) before[k] = old;
				_flags[key] = *value;
			}
			return before;
		}

		void Clear() { _flags.clear(); }
		std::size_t Size() const { return _flags.size(); }

	private:
		std::map<std::string, std::int32_t> _flags;
	};

	// a replay's beat or choice sets: effect arguments through a_applySaved (Scripts::ApplySets: the saved flags), every
	// other flag into a_overlay; returns {key: the value before} for both, which the page's Back sends back as sets
	template <class ApplySaved, class ReadSaved>
	nlohmann::json ApplyReplaySets(const nlohmann::json& a_sets, FlagOverlay& a_overlay, ApplySaved&& a_applySaved,
		ReadSaved&& a_readSaved)
	{
		nlohmann::json before = a_applySaved(EffectArguments(a_sets));
		if (!before.is_object()) before = nlohmann::json::object();
		for (auto& [k, v] : a_overlay.Apply(StoryFlags(a_sets), a_readSaved).items()) before[k] = v;
		return before;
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
