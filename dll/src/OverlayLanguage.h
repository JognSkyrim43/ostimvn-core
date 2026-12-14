#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace OSV::OverlayLanguage
{
	// These indices are stored by MCM Helper and match config.json's Language menu.
	inline constexpr std::array<std::string_view, 15> kMcmCodes = {
		"auto", "en", "ru", "uk", "de", "fr", "es", "it", "pl", "pt", "cs", "tr", "ja", "zh", "ko"
	};

	// Native menu text uses the same language preference as the overlay.
	struct FollowText
	{
		const char* title;
		std::array<const char*, 4> buttons;
		const char* unavailable;
		const char* retry;
		const char* bringCast;
		const char* wait;
		const char* findBed;
		const char* findFurniture;
	};

	inline constexpr FollowText kFollowEnglish{
		"Where should the story begin?",
		{ "Start the scene here", "Keep following", "Stop following", "Talk" },
		"The story is unavailable here.",
		"Try a different place or stop following and ask about the story again.",
		"Wait for everyone to catch up, then try again.",
		"Wait until the actors are free, then try again.",
		"Find a free bed nearby, then try again.",
		"Find nearby furniture of the required type ({}) and try again."
	};

	inline constexpr FollowText kFollowRussian{
		"Где начать историю?",
		{ "Начать сцену здесь", "Продолжить путь", "Перестать следовать", "Поговорить" },
		"Здесь нельзя начать историю.",
		"Попробуйте другое место или прекратите сопровождение и снова спросите об истории.",
		"Дождитесь остальных участников и попробуйте снова.",
		"Подождите, пока участники освободятся, и попробуйте снова.",
		"Найдите свободную кровать поблизости и попробуйте снова.",
		"Найдите поблизости свободную мебель нужного типа ({}) и попробуйте снова."
	};

	// The corner notice when the start guard refuses a story or scene. {} is the character's name.
	struct RefusalText
	{
		const char* loading;
		const char* absent;
		const char* absentSomeone;
		const char* generic;
		const char* furniture;   // {} is the furniture type the story needs (a "no-<type>" reason)
	};

	inline constexpr RefusalText kRefusalEnglish{
		"Not now: the game is still loading. Try again in a moment.",
		"{} isn't nearby. Try again when they're close.",
		"Someone the story needs isn't nearby. Try again when everyone is close.",
		"Not now. Try again in a moment.",
		"The story can't start here: it needs a free {}."
	};

	inline constexpr RefusalText kRefusalRussian{
		"Сейчас нельзя: игра ещё загружается. Попробуйте снова через минуту.",
		"{} не рядом. Попробуйте снова, когда персонаж будет близко.",
		"Кто-то из нужных истории персонажей не рядом. Попробуйте снова, когда все будут близко.",
		"Сейчас нельзя. Попробуйте снова через минуту.",
		"История не может начаться здесь: нужна свободная мебель ({})."
	};

	inline constexpr const RefusalText& RefusalStrings(std::string_view a_preference, std::string_view a_game)
	{
		return (a_preference == "ru" || (a_preference == "auto" && a_game == "russian")) ? kRefusalRussian : kRefusalEnglish;
	}

	// a_why is the start guard's reason (SceneStart.cpp StartBlockerOnGame, StartGuard::kPending). Only a character who is
	// missing from a loaded cell gets the "not nearby" notice; a loading screen, fade, the player's own cell and a
	// missing 3D model all mean the world is still loading.
	inline std::string RefusalNotice(const RefusalText& a_text, std::string_view a_why)
	{
		constexpr std::string_view kNotLoadedCell = " is not in a loaded cell";
		constexpr std::string_view kCastNotLoaded = "an actor of the cast is not loaded";
		if (a_why == "loading-screen" || a_why == "fade" || a_why == "pending" || a_why.ends_with(" has no 3D loaded")) return a_text.loading;
		if (a_why == kCastNotLoaded) return a_text.absentSomeone;
		if (a_why.starts_with("no-") && a_why.size() > 3) {   // CheckScript's furniture key: OStim's type, "doublebed" read as "double bed"
			std::string type(a_why.substr(3));
			for (auto& c : type) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));   // "no-Chair"
			if (type.size() > 3 && type.ends_with("bed")) type.insert(type.size() - 3, " ");
			std::string out = a_text.furniture;
			const auto at = out.find("{}");
			if (at != std::string::npos) out.replace(at, 2, type);
			return out;
		}
		if (a_why.ends_with(kNotLoadedCell)) {
			const auto who = a_why.substr(0, a_why.size() - kNotLoadedCell.size());
			if (who == "the player") return a_text.loading;
			std::string out = a_text.absent;
			const auto at = out.find("{}");
			if (at != std::string::npos) out.replace(at, 2, who);
			return out;
		}
		return a_text.generic;
	}

	inline constexpr const FollowText& FollowStrings(std::string_view a_preference, std::string_view a_game)
	{
		return (a_preference == "ru" || (a_preference == "auto" && a_game == "russian")) ? kFollowRussian : kFollowEnglish;
	}

	inline constexpr std::string_view FollowHint(const FollowText& a_text, std::string_view a_reason)
	{
		if (a_reason == "no-bed") return a_text.findBed;
		if (a_reason.starts_with("no-") && a_reason.size() > 3) return a_text.findFurniture;
		if (a_reason == "nearby") return a_text.bringCast;
		if (a_reason == "busy" || a_reason == "pending") return a_text.wait;
		return a_text.retry;
	}

	inline bool IsCode(std::string_view a_code)
	{
		return a_code == "auto" || (a_code.size() == 2 && std::ranges::all_of(a_code, [](char c) { return c >= 'a' && c <= 'z'; }));
	}

	inline int McmIndex(std::string_view a_code)
	{
		const auto it = std::ranges::find(kMcmCodes, a_code);
		return it == kMcmCodes.end() ? -1 : static_cast<int>(it - kMcmCodes.begin());
	}

	inline std::string Load(const std::filesystem::path& a_path, int a_mcmIndex)
	{
		std::ifstream in(a_path);
		std::string code;
		if (std::getline(in, code) && IsCode(code) && McmIndex(code) < 0) return code;
		return std::string(kMcmCodes[std::clamp(a_mcmIndex, 0, static_cast<int>(kMcmCodes.size()) - 1)]);
	}

	// MCM Helper owns its settings INI. Keep additional codes in a separate file
	// so that writing any other MCM setting cannot discard the overlay preference.
	inline bool Save(const std::filesystem::path& a_path, std::string_view a_code)
	{
		if (!IsCode(a_code)) return false;
		std::error_code ec;
		if (McmIndex(a_code) >= 0) {
			std::filesystem::remove(a_path, ec);
			return !ec;
		}

		std::filesystem::create_directories(a_path.parent_path(), ec);
		if (ec) return false;
		auto pending = a_path;
		pending += ".tmp";
		std::ofstream out(pending, std::ios::trunc);
		out << a_code << '\n';
		out.close();
		if (out) {
			std::filesystem::rename(pending, a_path, ec);
			if (!ec) return true;
		}
		std::filesystem::remove(pending, ec);
		return false;
	}
}
