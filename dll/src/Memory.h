#pragma once

// Story memories for SkyrimNet (SkyrimNet.cpp sends them): which text a finished story run reports, filled in and
// cleaned, and the once-per-run guard. No game types here, so the native tests (dll/tests/Memory.cpp) cover it.
//
// The author fields (docs/reference.md, "Memory for SkyrimNet"):
//   story  "memory"             what happened, sent when the story reaches an end beat
//   story  "memoryInterrupted"  sent when the run ends early (End, the scene stopped); without it nothing is sent
//   beat   "memory"             on an end beat: replaces the story's "memory" when the run ends there
// Each is a text: a string, or { "en": ..., "de": ... } (English first: SkyrimNet's model reads it).

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>

namespace OSV::Memory
{
	using json = nlohmann::json;

	constexpr std::size_t kMaxChars = 400;   // code points sent per event; longer texts are cut at a word

	// A text field in English, else the pack's main language, else the first language it has. "" when it is none.
	inline std::string PickText(const json& a_text, const std::string& a_main)
	{
		if (a_text.is_string()) return a_text.get<std::string>();
		if (!a_text.is_object()) return {};
		for (const auto& code : { std::string("en"), a_main }) {
			const auto it = a_text.find(code);
			if (it != a_text.end() && it->is_string() && !it->get<std::string>().empty()) return it->get<std::string>();
		}
		for (const auto& [code, value] : a_text.items())
			if (value.is_string() && !value.get<std::string>().empty()) return value.get<std::string>();
		return {};
	}

	enum class From
	{
		None,          // the author gave nothing for this ending
		Beat,          // the end beat's own "memory"
		Story,         // the story's "memory"
		Interrupted    // the story's "memoryInterrupted"
	};

	struct Picked
	{
		std::string text;   // raw, placeholders not filled yet
		From        from = From::None;
	};

	// The author's text for this ending of a script (a version carries its main script's story fields, Inheritance.cpp).
	// a_completed: the run reached an end beat (a_beat); otherwise it was cut short. a_failed: the story could not play
	// at all, which is no memory.
	inline Picked Pick(const json& a_script, const std::string& a_beat, bool a_completed, bool a_failed)
	{
		if (!a_script.is_object() || a_failed) return {};
		const auto main = a_script.value("language", std::string("en"));
		const auto field = [&](const json& a_obj, const char* a_key) {
			const auto it = a_obj.find(a_key);
			return it == a_obj.end() ? std::string() : PickText(*it, main);
		};
		if (!a_completed) {
			auto t = field(a_script, "memoryInterrupted");
			return t.empty() ? Picked{} : Picked{ std::move(t), From::Interrupted };
		}
		const auto beats = a_script.find("beats");
		if (!a_beat.empty() && beats != a_script.end() && beats->is_object()) {
			auto beat = beats->find(a_beat);
			if (beat == beats->end()) {   // the page names beats as written; be lenient about case like CanonicalBeat
				for (auto it = beats->begin(); it != beats->end(); ++it) {
					std::string a = it.key(), b = a_beat;
					for (auto* s : { &a, &b })
						for (auto& c : *s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
					if (a == b) { beat = it; break; }
				}
			}
			if (beat != beats->end() && beat->is_object())
				if (auto t = field(*beat, "memory"); !t.empty()) return { std::move(t), From::Beat };
		}
		auto t = field(a_script, "memory");
		return t.empty() ? Picked{} : Picked{ std::move(t), From::Story };
	}

	// {player}, {partner}, {partner2}, {partners}, {<role>}: a_name returns the name, or nullopt for an unknown word,
	// which stays as the bare word (the checker reports unknown placeholders).
	inline std::string Fill(const std::string& a_text, const std::function<std::optional<std::string>(const std::string&)>& a_name)
	{
		std::string out;
		out.reserve(a_text.size());
		for (std::size_t i = 0; i < a_text.size();) {
			if (a_text[i] == '{') {
				const auto close = a_text.find('}', i + 1);
				if (close != std::string::npos) {
					const auto key = a_text.substr(i + 1, close - i - 1);
					const auto name = a_name(key);
					out += name ? *name : key;
					i = close + 1;
					continue;
				}
			}
			out += a_text[i++];
		}
		return out;
	}

	// One line of plain text: tags (<i>...</i>) and asterisks dropped, every run of white space one space, trimmed, at
	// most kMaxChars code points (cut at the last space, "..." added). UTF-8 is never cut inside a character.
	inline std::string Clean(const std::string& a_text, std::size_t a_max = kMaxChars)
	{
		std::string flat;
		bool space = false;
		for (std::size_t i = 0; i < a_text.size(); ++i) {
			const unsigned char c = static_cast<unsigned char>(a_text[i]);
			if (c == '<') {
				const auto close = a_text.find('>', i + 1);
				if (close != std::string::npos && close - i <= 32) { i = close; continue; }
			}
			if (c == '*') continue;
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { space = !flat.empty(); continue; }
			if (space) flat += ' ';
			space = false;
			flat += static_cast<char>(c);
		}
		// code points: count the bytes that do not continue a character
		std::size_t points = 0, cut = flat.size();
		for (std::size_t i = 0; i < flat.size(); ++i) {
			if ((static_cast<unsigned char>(flat[i]) & 0xC0) == 0x80) continue;
			if (points == a_max) { cut = i; break; }
			++points;
		}
		if (cut == flat.size()) return flat;
		const std::string dots = "...";
		// room for the dots, then back to the last space (when one is in the second half) so no word is cut
		std::size_t keep = cut;
		for (int n = 0; n < 3 && keep > 0;) {
			--keep;
			if ((static_cast<unsigned char>(flat[keep]) & 0xC0) != 0x80) ++n;
		}
		const auto sp = flat.rfind(' ', keep);
		if (sp != std::string::npos && sp > keep / 2) keep = sp;
		auto out = flat.substr(0, keep);
		while (!out.empty() && (out.back() == ' ' || out.back() == ',' || out.back() == ';' || out.back() == ':')) out.pop_back();
		return out + dots;
	}

	// "Lydia", "Lydia and Aela", "Lydia, Aela and Mjoll"
	inline std::string JoinNames(const std::vector<std::string>& a_names)
	{
		std::string out;
		for (std::size_t i = 0; i < a_names.size(); ++i) {
			if (i) out += i + 1 == a_names.size() ? " and " : ", ";
			out += a_names[i];
		}
		return out;
	}

	inline const char* TimeOfDay(float a_hour)
	{
		if (a_hour >= 5.0f && a_hour < 12.0f) return "morning";
		if (a_hour >= 12.0f && a_hour < 17.0f) return "afternoon";
		if (a_hour >= 17.0f && a_hour < 22.0f) return "evening";
		return "night";
	}

	// A cast role's display name (cast.<role>.name, a text like a line's), English first like the memory itself; ""
	// when the role has none, and the actor's game name is used.
	inline std::string CastName(const json& a_script, const std::string& a_role)
	{
		if (!a_script.is_object()) return {};
		const auto cast = a_script.find("cast");
		if (cast == a_script.end() || !cast->is_object()) return {};
		const auto role = cast->find(a_role);
		if (role == cast->end() || !role->is_object()) return {};
		const auto name = role->find("name");
		if (name == role->end()) return {};
		auto t = PickText(*name, a_script.value("language", std::string("en")));
		const auto b = t.find_first_not_of(" \t");
		return b == std::string::npos ? std::string() : t.substr(b, t.find_last_not_of(" \t") - b + 1);
	}

	// The line sent when a completed story has no memory of its own (the MCM's "auto summary"):
	//   "Hadvar and Gerdur spent an intimate evening together at Riverwood (A walk by the river)."
	//   "Hadvar, Gerdur and Hod spent an intimate evening together ..." (the player is the first name of the list)
	//   watch story: "Hadvar watched Gerdur and Hod share an intimate evening at Riverwood (By the fire)."
	inline std::string AutoLine(const std::string& a_player, const std::vector<std::string>& a_npcs, bool a_watch,
		const char* a_timeOfDay, const std::string& a_place, const std::string& a_title)
	{
		if (a_npcs.empty()) return {};
		std::vector<std::string> all{ a_player };
		all.insert(all.end(), a_npcs.begin(), a_npcs.end());
		std::string out = a_watch ? a_player + " watched " + JoinNames(a_npcs) + " share an intimate " + a_timeOfDay
		                          : JoinNames(all) + " spent an intimate " + a_timeOfDay + " together";
		if (!a_place.empty()) out += " at " + a_place;
		if (!a_title.empty()) out += " (" + a_title + ")";
		return out + ".";
	}

	// What a finished run sends, before any name is filled in.
	struct Plan
	{
		bool        send = false;
		bool        autoLine = false;   // build the generic line (no author text)
		std::string text;               // the author's raw text when !autoLine
		std::string why;                // for the log when nothing is sent
	};

	inline Plan Decide(bool a_skyrimNet, bool a_enabled, bool a_autoEnabled, bool a_testOnly, std::size_t a_npcs,
		const Picked& a_picked, bool a_completed)
	{
		if (!a_skyrimNet) return { false, false, {}, "SkyrimNet is not installed" };
		if (!a_enabled) return { false, false, {}, "off in the settings" };
		if (a_testOnly) return { false, false, {}, "a dev test" };
		if (!a_npcs) return { false, false, {}, "no one in the cast besides the player" };
		if (a_picked.from != From::None) return { true, false, a_picked.text, {} };
		if (!a_completed) return { false, false, {}, "interrupted, and the story has no memoryInterrupted" };
		if (!a_autoEnabled) return { false, false, {}, "no memory in the story, and the auto summary is off" };
		return { true, true, {}, {} };
	}

	// SkyrimNet's Global AI switch as its own config file has it (Data/SKSE/Plugins/SkyrimNet/config/SkyrimNet.yaml):
	// "general:" at the top level, then an indented "globalAIEnabled: true|false" before the next top-level key.
	// nullopt when the file has no such line (then the API's answer decides).
	inline std::optional<bool> GlobalAiFromYaml(const std::string& a_yaml)
	{
		bool inGeneral = false;
		std::size_t pos = 0;
		while (pos <= a_yaml.size()) {
			auto end = a_yaml.find('\n', pos);
			if (end == std::string::npos) end = a_yaml.size();
			std::string line = a_yaml.substr(pos, end - pos);
			pos = end + 1;
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (const auto hash = line.find('#'); hash != std::string::npos) line.erase(hash);
			const auto first = line.find_first_not_of(" \t");
			if (first == std::string::npos) continue;
			const auto last = line.find_last_not_of(" \t");
			const std::string body = line.substr(first, last - first + 1);
			if (first == 0) {
				inGeneral = body == "general:";
				continue;
			}
			if (!inGeneral || !body.starts_with("globalAIEnabled:")) continue;
			auto value = body.substr(16);
			value.erase(0, value.find_first_not_of(" \t"));
			if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
				value = value.substr(1, value.size() - 2);
			if (value == "true" || value == "True" || value == "TRUE") return true;
			if (value == "false" || value == "False" || value == "FALSE") return false;
			return std::nullopt;
		}
		return std::nullopt;
	}

	// Once per story run: the run id (else the script and scene epoch) is remembered for the session's last runs.
	class OncePerRun
	{
	public:
		bool First(const std::string& a_key)
		{
			if (a_key.empty() || !_seen.insert(a_key).second) return false;
			_order.push_back(a_key);
			if (_order.size() > kKeep) {
				_seen.erase(_order.front());
				_order.pop_front();
			}
			return true;
		}

	private:
		static constexpr std::size_t kKeep = 256;
		std::set<std::string>   _seen;
		std::deque<std::string> _order;
	};
}
