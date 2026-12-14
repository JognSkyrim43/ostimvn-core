#include "OverlayLanguage.h"

#include <chrono>
#include <iostream>

int main()
{
	using namespace OSV::OverlayLanguage;
	const auto path = std::filesystem::temp_directory_path() /
		("osv-language-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	const auto check = [](bool a_condition, const char* a_message) {
		if (!a_condition) std::cerr << a_message << '\n';
		return a_condition;
	};

	bool ok = check(McmIndex("auto") == 0 && McmIndex("ru") == 2 && McmIndex("de") == 4 && McmIndex("ko") == 14,
		"Stored MCM indices must keep their original meaning");
	ok &= check(Load(path, 4) == "de", "A legacy MCM setting must load without an overlay file");
	ok &= check(McmIndex("nl") == -1 && Save(path, "nl") && Load(path, 4) == "nl",
		"A story-supplied language must survive a fresh read with a predefined MCM setting");
	ok &= check(!Save(path, "auto\n") && Load(path, 1) == "nl", "Invalid codes must leave the saved choice intact");
	ok &= check(Save(path, "sv") && Load(path, 4) == "sv", "A new story-supplied code must replace the saved one");
	ok &= check(Save(path, "auto") && !std::filesystem::exists(path) && Load(path, 2) == "ru",
		"A predefined selection must clear the overlay override and use the MCM index again");
	const auto& followEnglish = FollowStrings("en", "russian");
	const auto& followRussian = FollowStrings("auto", "russian");
	ok &= check(std::string_view(followEnglish.buttons.front()) == "Start the scene here" &&
		std::string_view(followEnglish.buttons.back()) == "Talk" && &FollowStrings("de", "russian") == &followEnglish,
		"The follow menu must use the explicit preference with an English fallback");
	ok &= check(&FollowStrings("ru", "english") == &followRussian &&
		std::string_view(followRussian.buttons.back()) != followEnglish.buttons.back(),
		"The follow menu must use Russian with either explicit Russian or Auto on Russian Skyrim");
	for (const auto* language : { &followEnglish, &followRussian }) {
		ok &= check(FollowHint(*language, "no-bed") == language->findBed &&
			FollowHint(*language, "no-chair") == language->findFurniture &&
			FollowHint(*language, "nearby") == language->bringCast &&
			FollowHint(*language, "busy") == language->wait &&
			FollowHint(*language, "") == language->retry,
			"Follow refusal hints must distinguish furniture, missing cast and busy actors");
	}
	const auto& en = kRefusalEnglish;
	ok &= check(RefusalNotice(en, "Colette Marence is not in a loaded cell") == "Colette Marence isn't nearby. Try again when they're close.",
		"A cast member missing from a loaded cell must be named in the notice, not blamed on loading");
	ok &= check(RefusalNotice(en, "loading-screen") == en.loading && RefusalNotice(en, "pending") == en.loading &&
		RefusalNotice(en, "the player is not in a loaded cell") == en.loading &&
		RefusalNotice(en, "Colette Marence has no 3D loaded") == en.loading,
		"Real loading reasons must keep the loading notice");
	ok &= check(RefusalNotice(en, "an actor of the cast is not loaded") == en.absentSomeone && RefusalNotice(en, "other") == en.generic,
		"Other reasons must not claim the game is loading");
	ok &= check(RefusalNotice(en, "no-doublebed") == "The story can't start here: it needs a free double bed." &&
		RefusalNotice(en, "no-Chair") == "The story can't start here: it needs a free chair.",
		"a furniture refusal after a destination's travel names the furniture");
	ok &= check(RefusalNotice(kRefusalRussian, "Колетт is not in a loaded cell").starts_with("Колетт не рядом") &&
		&RefusalStrings("auto", "russian") == &kRefusalRussian && &RefusalStrings("de", "russian") == &kRefusalEnglish,
		"The refusal notice must follow the overlay language");
	return ok ? 0 : 1;
}
