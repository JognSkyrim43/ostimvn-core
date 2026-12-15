#include "Memory.h"

#include <iostream>

namespace
{
	int g_fail = 0;
	void Expect(bool a_ok, const char* a_what)
	{
		if (a_ok) return;
		std::cerr << "FAIL: " << a_what << "\n";
		++g_fail;
	}

	std::size_t Points(const std::string& a_s)
	{
		std::size_t n = 0;
		for (unsigned char c : a_s) n += (c & 0xC0) != 0x80;
		return n;
	}

	bool ValidUtf8(const std::string& a_s)
	{
		for (std::size_t i = 0; i < a_s.size();) {
			const unsigned char c = a_s[i];
			const std::size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
			if (!len || i + len > a_s.size()) return false;
			for (std::size_t k = 1; k < len; ++k)
				if ((static_cast<unsigned char>(a_s[i + k]) & 0xC0) != 0x80) return false;
			i += len;
		}
		return true;
	}
}

int main()
{
	using namespace OSV::Memory;
	using nlohmann::json;

	const auto script = json::parse(R"({
		"language": "de",
		"memory": { "de": "{player} und {lydia} ...", "en": "{player} and {lydia} watched the stars." },
		"memoryInterrupted": "{lydia} and {player} were interrupted.",
		"beats": {
			"kiss": { "end": true, "memory": "{lydia} kissed {player} by the fire." },
			"Leave": { "end": true },
			"empty": { "end": true, "memory": "" }
		}
	})");

	// which text: the end beat's, else the story's (English first), the interrupted one only when cut short
	auto p = Pick(script, "kiss", true, false);
	Expect(p.from == From::Beat && p.text == "{lydia} kissed {player} by the fire.", "the end beat's memory wins");
	p = Pick(script, "leave", true, false);   // the page's beat id in another case
	Expect(p.from == From::Story && p.text == "{player} and {lydia} watched the stars.", "an end beat without one: the story's, in English");
	p = Pick(script, "empty", true, false);
	Expect(p.from == From::Story, "an empty beat memory falls back to the story's");
	p = Pick(script, "", false, false);
	Expect(p.from == From::Interrupted && p.text == "{lydia} and {player} were interrupted.", "cut short: memoryInterrupted");
	p = Pick(script, "kiss", false, true);
	Expect(p.from == From::None, "a story that failed to play sends nothing");
	auto plain = script;
	plain.erase("memoryInterrupted");
	Expect(Pick(plain, "", false, false).from == From::None, "cut short without memoryInterrupted: nothing");
	Expect(PickText(json::parse(R"({"de": "Hallo"})"), "de") == "Hallo", "no English: the main language");
	Expect(PickText(json(42), "en").empty(), "a wrong type is no text");

	// names
	const auto name = [](const std::string& k) -> std::optional<std::string> {
		if (k == "player") return "Hadvar";
		if (k == "lydia") return "Lydia";
		return std::nullopt;
	};
	Expect(Fill("{lydia} kissed {player} by the fire.", name) == "Lydia kissed Hadvar by the fire.", "placeholders filled");
	Expect(Fill("{lydia} met {stranger} {", name) == "Lydia met stranger {", "an unknown placeholder keeps its word; a lone brace stays");

	// cleaned and capped
	Expect(Clean("  <i>Lydia</i> *smiles*\n\n at   Hadvar. ") == "Lydia smiles at Hadvar.", "markup and white space");
	std::string longText;
	for (int i = 0; i < 120; ++i) longText += "Lydia ждала. ";
	const auto cut = Clean(longText);
	Expect(Points(cut) <= kMaxChars, "at most kMaxChars code points");
	Expect(ValidUtf8(cut), "the cut never splits a character");
	Expect(cut.size() >= 3 && cut.substr(cut.size() - 3) == "...", "a cut text ends with ...");
	Expect(cut.find("жда...") == std::string::npos && cut.find("Lyd...") == std::string::npos, "cut at a word");
	const std::string exact(kMaxChars, 'a');
	Expect(Clean(exact) == exact, "a text of exactly the limit is kept whole");

	// the generic line
	Expect(AutoLine("Hadvar", { "Gerdur" }, false, "evening", "Hod and Gerdur's House", "") ==
		"Hadvar and Gerdur spent an intimate evening together at Hod and Gerdur's House.", "auto line, one NPC");
	Expect(AutoLine("Hadvar", { "Gerdur", "Hod", "Frodnar" }, true, "night", "", "By the fire") ==
		"Hadvar watched Gerdur, Hod and Frodnar share an intimate night (By the fire).", "auto line, watch story, no place");
	Expect(AutoLine("Prisoner", { "Mirabelle Ervine", "Faralda" }, false, "evening", "Hall of the Elements", "") ==
		"Prisoner, Mirabelle Ervine and Faralda spent an intimate evening together at Hall of the Elements.",
		"auto line, three people: one list with the player first, not 'A and B and C'");
	Expect(AutoLine("Hadvar", {}, false, "night", "x", "y").empty(), "no NPC, no line");

	// a cast role's display name: English first like the memory, else the main language; none, empty or blank: ""
	const auto cast = json::parse(R"({
		"language": "ru",
		"cast": {
			"colette": { "id": "x", "name": { "ru": "Колетта", "en": "Colette" } },
			"tolfdir": { "id": "y", "name": { "ru": "Толфдир" } },
			"blank": { "id": "z", "name": "  " },
			"plain": { "id": "w" }
		}
	})");
	Expect(CastName(cast, "colette") == "Colette", "display name: English first");
	Expect(CastName(cast, "tolfdir") == "Толфдир", "display name: the main language when no English");
	Expect(CastName(cast, "blank").empty() && CastName(cast, "plain").empty() && CastName(cast, "nobody").empty(),
		"no usable display name: the game name is kept");
	Expect(std::string(TimeOfDay(23.5f)) == "night" && std::string(TimeOfDay(4.9f)) == "night" && std::string(TimeOfDay(18.f)) == "evening",
		"time of day wraps past midnight");

	// what gets sent
	const Picked none{}, story{ "x", From::Story }, interrupted{ "y", From::Interrupted };
	Expect(!Decide(false, true, true, false, 1, story, true).send, "SkyrimNet absent: nothing is sent, even with a memory");
	Expect(!Decide(true, false, true, false, 1, story, true).send, "off in the settings");
	Expect(!Decide(true, true, true, true, 1, story, true).send, "dev tests send nothing");
	Expect(!Decide(true, true, true, false, 0, story, true).send, "a solo story has no one to remember");
	auto d = Decide(true, true, true, false, 2, story, true);
	Expect(d.send && !d.autoLine && d.text == "x", "the author's memory");
	Expect(Decide(true, true, false, false, 1, interrupted, false).send, "an interrupted memory does not need the auto setting");
	d = Decide(true, true, true, false, 1, none, true);
	Expect(d.send && d.autoLine, "completed without a memory: the auto line");
	Expect(!Decide(true, true, false, false, 1, none, true).send, "auto line off");
	Expect(!Decide(true, true, true, false, 1, none, false).send, "interrupted without memoryInterrupted: no auto line");

	// once per run (Replay plays the same run again)
	OncePerRun once;
	Expect(once.First("s1-3") && !once.First("s1-3") && once.First("s1-4"), "a run reports once");
	Expect(!once.First(""), "no key, no send");
	for (int i = 0; i < 300; ++i) once.First("r" + std::to_string(i));
	Expect(!once.First("r299"), "recent runs are remembered");

	// SkyrimNet.yaml's Global AI switch: only general.globalAIEnabled counts (playtest mode writes false there)
	Expect(GlobalAiFromYaml("game:\n  x: 1\ngeneral:\n  showInGameNotifications: true\n  globalAIEnabled: false\nbooks:\n  readingMode: auto\n") == false,
		"yaml: general.globalAIEnabled false");
	Expect(GlobalAiFromYaml("general:\r\n  globalAIEnabled: true # on\r\n") == true, "yaml: CRLF and a comment");
	Expect(!GlobalAiFromYaml("other:\n  globalAIEnabled: false\ngeneral:\n  showInGameNotifications: true\n").has_value(),
		"yaml: the key under another section does not count");
	Expect(!GlobalAiFromYaml("").has_value(), "yaml: empty file");

	return g_fail ? 1 : 0;
}
