// Settings. One source of truth (the DLL), read in this order; WatchCamera skips the shipped MCM default:
//   1. Data/SKSE/Plugins/OStimVN.ini          key = value, ; comments, [sections] ignored (Enabled, Show, Cursor, ...)
//   2. Data/MCM/Config/OStimVN/settings.ini   the MCM's defaults (MCM Helper's format: [Overlay] iTextSize = 1)
//   3. Data/MCM/Settings/OStimVN.ini          the player's MCM values (MCM Helper writes it; so do we, see below)
// Read through the MO2 VFS (current dir = game root). The MCM script (OStimVN_MCM.psc) calls OStimVN.MCMSet on every
// change and OStimVN.SettingsChanged on start and load (Mcm.cpp); the page changes its own settings with op "settings".
// A page change is saved where the MCM reads it: through MCM Helper's own SetModSetting* (its cache and file stay
// right) when MCM Helper and our MCM config are installed, else straight into file 3 in MCM Helper's format.
#include "Settings.h"
#include "View.h"
#include "ReviewNotes.h"
#include "Text.h"
#include "OverlayLanguage.h"

namespace OSV
{
	Settings& GetSettings()
	{
		static Settings s;
		return s;
	}

	std::string GameRelative(const std::string& a_rel)
	{
		std::error_code ec;
		return (std::filesystem::current_path(ec) / std::filesystem::path(a_rel)).string();
	}

	namespace
	{
		constexpr const char* kMcmMod = "OStimVN";   // MCM Helper's mod name (MCM/Config/OStimVN)
		constexpr int kWatchUseIni = 4;              // MCM "Use INI setting"
		int g_iniWatchCamera = 0;
		constexpr const char* kLanguageFile = "Data/MCM/Settings/OStimVN.language";
		const std::array<const char*, 5>  kLevels = { "trace", "debug", "info", "warn", "err" };

		// the overlay's own settings (the page's Settings panel); g_pageLock: the web server reads them on its threads
		struct Page
		{
			bool        portraits = true;
			int         psize = 55;     // 30..100
			int         size = 1;       // 0 small, 1 medium, 2 large
			bool        textBg = true;
			bool        offerReplay = true;
			int         labels = 0;     // 0 first scenes, 1 always, 2 never
			std::string lang = "auto";
			bool        reviewNotes = false;
			std::string reviewKey = "KeyN";
			std::string focusKey = "KeyV";   // a seated watch: the key that switches the camera between the scene and the seat
			std::string viewKey = "KeyC";    // the camera selector: the key that steps to the next view (Pov.cpp)
			int         starts = 0;     // scenes seen (the labels show for the first few)
		};
		Page       g_page;
		std::mutex g_pageLock;

		std::string Trim(std::string a_s)
		{
			const auto ws = " \t\r\n";
			const auto b = a_s.find_first_not_of(ws);
			if (b == std::string::npos) return {};
			return a_s.substr(b, a_s.find_last_not_of(ws) - b + 1);
		}

		using Text::Lower;

		std::uint32_t ParseUInt(const std::string& a_v, std::uint32_t a_def)
		{
			try {
				return static_cast<std::uint32_t>(std::stoul(a_v, nullptr, 0));   // 199 or 0xC7
			} catch (...) {
				return a_def;
			}
		}

		int ParseInt(const std::string& a_v, int a_def)
		{
			try {
				return std::stoi(a_v, nullptr, 0);
			} catch (...) {
				return a_def;
			}
		}

		bool ParseBool(const std::string& a_v, bool a_def)
		{
			const auto v = Lower(a_v);
			if (v == "1" || v == "true") return true;
			if (v == "0" || v == "false") return false;
			return a_def;
		}

		bool ReviewKeyValid(std::string_view a_code)
		{
			return (a_code.size() == 4 && a_code.starts_with("Key") && a_code.back() >= 'A' && a_code.back() <= 'Z') ||
			       (a_code.size() == 6 && a_code.starts_with("Digit") && a_code.back() >= '0' && a_code.back() <= '9');
		}

		/** key = value lines of an ini (sections ignored: every key is unique); comments after ';' dropped */
		std::vector<std::pair<std::string, std::string>> ReadIni(const std::string& a_path)
		{
			std::vector<std::pair<std::string, std::string>> out;
			std::ifstream in(a_path);
			if (!in) return out;
			std::string line;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
				const auto eq = line.find('=');
				if (eq == std::string::npos) continue;
				auto val = Trim(line.substr(eq + 1));
				if (const auto sc = val.find(';'); sc != std::string::npos) val = Trim(val.substr(0, sc));
				out.emplace_back(Trim(line.substr(0, eq)), val);
			}
			return out;
		}

		void SetShow(int a_v)   // the MCM's "Show the overlay": 0 never, 1 story scenes (api), 2 every scene (all)
		{
			auto& s = GetSettings();
			s.enabled = a_v != 0;
			if (a_v != 0) s.showAll = a_v == 2;
		}

		/** one setting from any of the three files; true when the value changed (unknown keys: false) */
		bool Apply(const std::string& a_key, const std::string& a_val)
		{
			auto& s = GetSettings();
			const auto key = Lower(a_key);
			std::scoped_lock l(g_pageLock);
			auto& p = g_page;
			auto set = [](auto& a_field, auto a_v) {
				if (a_field == a_v) return false;
				a_field = a_v;
				return true;
			};
			// OStimVN.ini
			if (key == "enabled") return set(s.enabled, ParseBool(a_val, s.enabled));
			if (key == "show") {
				const auto v = Lower(a_val);
				if (v == "all") return set(s.showAll, true);
				if (v == "api") return set(s.showAll, false);
				logger::warn("settings: Show = '{}' is not api or all; using {}", a_val, s.showAll ? "all" : "api");
				return false;
			}
			if (key == "cursor" || key == "bcursor") return set(s.cursor, ParseBool(a_val, s.cursor));
			if (key == "cursorkey" || key == "icursorkey") {
				const auto v = static_cast<std::uint32_t>(std::max(0, ParseInt(a_val, 0)));   // the MCM's keymap clears to -1
				return s.cursorKey.exchange(v > 281 ? 0u : v) != (v > 281 ? 0u : v);
			}
			if (key == "pollms") return set(s.pollMs, std::clamp(ParseUInt(a_val, s.pollMs), 100u, 5000u));
			if (key == "page") return set(s.page, a_val);
			if (key == "webport" || key == "swebport") return set(s.webPort, std::min(ParseUInt(a_val, s.webPort), 65535u));
			if (key == "loglevel") return set(s.logLevel, a_val);
			if (key == "bprivatebystanders") return set(s.privateBystanders, ParseBool(a_val, s.privateBystanders));
			if (key == "ibystanderradius") return set(s.bystanderRadius, std::clamp(ParseInt(a_val, s.bystanderRadius), 500, 2500));
			if (key == "bfollowme") return set(s.followMe, ParseBool(a_val, s.followMe));
			if (key == "skyrimnetmemory" || key == "bskyrimnetmemory") return set(s.skyrimNetMemory, ParseBool(a_val, s.skyrimNetMemory));
			if (key == "skyrimnetautomemory" || key == "bskyrimnetautomemory") return set(s.skyrimNetAuto, ParseBool(a_val, s.skyrimNetAuto));
			if (key == "watchcamera" || key == "iwatchcamera") {   // auto | cinematic | ostim | off; MCM values 0-3 plus Use INI
				const auto v = Lower(a_val);
				if (key == "iwatchcamera" && ParseInt(v, -1) == kWatchUseIni) return set(s.watchCamera, g_iniWatchCamera);
				const int  n = v == "auto" ? 0 : v == "cinematic" ? 1 : v == "ostim" ? 2 : v == "off" ? 3 : std::clamp(ParseInt(a_val, s.watchCamera), 0, 3);
				return set(s.watchCamera, n);
			}
			if (key == "camerareframe" || key == "bcamerareframe") return set(s.cameraReframe, ParseBool(a_val, s.cameraReframe));
			if (key == "camerareframedelayms") return set(s.cameraReframeMs, std::clamp(ParseUInt(a_val, s.cameraReframeMs), 0u, 5000u));
			if (key == "scenewarmth" || key == "bscenewarmth") return set(s.sceneWarmth, ParseBool(a_val, s.sceneWarmth));
			if (key == "povfocus" || key == "bpovfocus") return set(s.povFocus, ParseBool(a_val, s.povFocus));
			if (key == "povfocussettlems") return set(s.povFocusSettleMs, std::clamp(ParseUInt(a_val, s.povFocusSettleMs), 50u, 3000u));
			if (key == "hideheadfirstperson" || key == "bhideheadfirstperson") return set(s.hideHeadFirstPerson, ParseBool(a_val, s.hideHeadFirstPerson));
			if (key == "questgivermarkers" || key == "bquestgivermarkers") return set(s.questGiverMarkers, ParseBool(a_val, s.questGiverMarkers));
			if (key == "questgivermarkermodel") return set(s.questGiverMarkerModel, a_val);
			if (key == "watchdistance") return set(s.watchDistance, std::clamp(ParseUInt(a_val, s.watchDistance), 500u, 20000u));
			if (key == "commands") return set(s.devCommands, ParseBool(a_val, s.devCommands));   // [Dev]
			if (key == "testing") return set(s.devTesting, ParseBool(a_val, s.devTesting));      // [Dev]
			// the MCM
			if (key == "ishow") {
				const bool was = s.enabled, wasAll = s.showAll;
				SetShow(std::clamp(ParseInt(a_val, 1), 0, 2));
				return was != s.enabled || wasAll != s.showAll;
			}
			if (key == "iloglevel") return set(s.logLevel, std::string(kLevels[std::clamp(ParseInt(a_val, 2), 0, 4)]));
			if (key == "bportraits") return set(p.portraits, ParseBool(a_val, p.portraits));
			if (key == "iportraitsize") return set(p.psize, std::clamp(ParseInt(a_val, p.psize), 30, 100));
			if (key == "itextsize") return set(p.size, std::clamp(ParseInt(a_val, p.size), 0, 2));
			if (key == "btextbackground") return set(p.textBg, ParseBool(a_val, p.textBg));
			if (key == "bofferreplay") return set(p.offerReplay, ParseBool(a_val, p.offerReplay));
			if (key == "ilabels") return set(p.labels, std::clamp(ParseInt(a_val, p.labels), 0, 2));
			if (key == "ilanguage") {
				// A selection made in the MCM replaces any overlay-only language.
				const auto path = GameRelative(kLanguageFile);
				if (!OverlayLanguage::Save(path, "auto")) {
					logger::warn("settings: could not clear {}", path);
					return false;
				}
				return set(p.lang, OverlayLanguage::Load(path, ParseInt(a_val, 0)));
			}
			if (key == "breviewnotes") return set(p.reviewNotes, ParseBool(a_val, p.reviewNotes));
			if (key == "sreviewkey" && ReviewKeyValid(a_val)) return set(p.reviewKey, a_val);
			if (key == "sfocuskey" && ReviewKeyValid(a_val)) return set(p.focusKey, a_val);
			if (key == "sviewkey" && ReviewKeyValid(a_val)) return set(p.viewKey, a_val);
			if (key == "iscenestarts") return set(p.starts, std::clamp(ParseInt(a_val, 0), 0, 1000));
			return false;   // the MCM's info lines and buttons (sStoriesInfo, sReloadStories, ...)
		}

		void ApplyLogLevel()
		{
			const auto lvl = spdlog::level::from_str(GetSettings().logLevel);
			spdlog::default_logger()->set_level(lvl);
			spdlog::default_logger()->flush_on(lvl);
		}

		void ReadAll()
		{
			const char* files[] = { "Data/SKSE/Plugins/OStimVN.ini", "Data/MCM/Config/OStimVN/settings.ini", "Data/MCM/Settings/OStimVN.ini" };
			int languageIndex = 0;
			g_iniWatchCamera = GetSettings().watchCamera = 0;
			for (std::size_t i = 0; i < std::size(files); ++i) {
				const auto f = files[i];
				const auto path = GameRelative(f);
				std::error_code ec;
				if (!std::filesystem::exists(path, ec)) {
					logger::info("settings: {} not found", path);
					continue;
				}
				for (const auto& [k, v] : ReadIni(path)) {
					if (i == 1 && Lower(k) == "iwatchcamera") continue;   // only a saved MCM choice overrides the INI
					if (Lower(k) == "ilanguage") languageIndex = ParseInt(v, 0);
					else Apply(k, v);
				}
				if (i == 0) g_iniWatchCamera = GetSettings().watchCamera;
				logger::info("settings: read {}", path);
			}
			{
				std::scoped_lock l(g_pageLock);
				g_page.lang = OverlayLanguage::Load(GameRelative(kLanguageFile), languageIndex);
			}
			const auto& s = GetSettings();
			logger::info("settings: enabled={} show={} cursor={} cursorKey={} ({}) pollMs={} page='{}' log={} devCommands={} {}", s.enabled,
				s.showAll ? "all" : "api", s.cursor, s.cursorKey.load(), KeyName(s.cursorKey.load()), s.pollMs, s.page, s.logLevel, s.devCommands,
				PageSettings().dump());
		}

		// ---------------------------------------------------------------- saving the page's changes
		/** MCM Helper keeps our values (its SetModSetting* writes Data/MCM/Settings/OStimVN.ini and updates the menu) */
		bool McmHelperKeeps()
		{
			std::error_code ec;
			return GetModuleHandleW(L"MCMHelper.dll") && std::filesystem::exists(GameRelative("Data/MCM/Config/OStimVN/settings.ini"), ec);
		}

		/** one value into Data/MCM/Settings/OStimVN.ini ([section] key = value), other lines kept */
		bool WriteIni(const std::string& a_section, const std::string& a_key, const std::string& a_val)
		{
			const auto path = std::filesystem::path(GameRelative("Data/MCM/Settings/OStimVN.ini"));
			std::vector<std::string> lines;
			{
				std::ifstream in(path);
				std::string   line;
				while (std::getline(in, line)) {
					if (!line.empty() && line.back() == '\r') line.pop_back();
					lines.push_back(line);
				}
			}
			const auto head = "[" + a_section + "]";
			std::ptrdiff_t sec = -1, at = -1;
			for (std::size_t i = 0; i < lines.size(); ++i) {
				const auto t = Trim(lines[i]);
				if (!t.empty() && t[0] == '[') {
					if (sec >= 0) break;
					if (Lower(t) == Lower(head)) sec = static_cast<std::ptrdiff_t>(i);
					continue;
				}
				const auto eq = t.find('=');
				if (sec >= 0 && eq != std::string::npos && Lower(Trim(t.substr(0, eq))) == Lower(a_key)) {
					at = static_cast<std::ptrdiff_t>(i);
					break;
				}
			}
			const auto kv = a_key + " = " + a_val;
			if (at >= 0) lines[at] = kv;
			else if (sec >= 0) lines.insert(lines.begin() + sec + 1, kv);
			else {
				if (!lines.empty() && !Trim(lines.back()).empty()) lines.emplace_back();
				lines.push_back(head);
				lines.push_back(kv);
			}
			std::error_code ec;
			std::filesystem::create_directories(path.parent_path(), ec);
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			for (const auto& l : lines) out << l << "\r\n";
			if (!out) {
				logger::warn("settings: could not write {}", path.string());
				return false;
			}
			return true;
		}

		/** the page's change -> where the MCM reads it. a_id "iTextSize:Overlay"; a_bool: a toggle (b...) */
		void Save(const std::string& a_id, int a_value, bool a_bool)
		{
			if (McmHelperKeeps()) {
				if (const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
					if (a_bool) {
						auto args = RE::MakeFunctionArguments(RE::BSFixedString(kMcmMod), RE::BSFixedString(a_id), static_cast<bool>(a_value));
						vm->DispatchStaticCall("MCM", "SetModSettingBool", args, none);
					} else {
						auto args = RE::MakeFunctionArguments(RE::BSFixedString(kMcmMod), RE::BSFixedString(a_id), static_cast<std::int32_t>(a_value));
						vm->DispatchStaticCall("MCM", "SetModSettingInt", args, none);
					}
					logger::info("settings: {} = {} (through MCM Helper)", a_id, a_value);
					return;
				}
			}
			const auto colon = a_id.find(':');
			if (WriteIni(a_id.substr(colon + 1), a_id.substr(0, colon), std::to_string(a_value)))
				logger::info("settings: {} = {} (Data/MCM/Settings/OStimVN.ini)", a_id, a_value);
		}
	}

	std::string KeyName(std::uint32_t a_code)
	{
		static const std::map<std::uint32_t, const char*> names = {
			{ 1, "Esc" }, { 14, "Backspace" }, { 15, "Tab" }, { 28, "Enter" }, { 29, "Left Ctrl" }, { 42, "Left Shift" }, { 54, "Right Shift" },
			{ 56, "Left Alt" }, { 57, "Space" }, { 58, "Caps Lock" }, { 157, "Right Ctrl" }, { 184, "Right Alt" }, { 199, "Home" }, { 207, "End" },
			{ 201, "Page Up" }, { 209, "Page Down" }, { 210, "Insert" }, { 211, "Delete" }, { 71, "Numpad 7" }, { 72, "Numpad 8" }, { 73, "Numpad 9" },
			{ 75, "Numpad 4" }, { 76, "Numpad 5" }, { 77, "Numpad 6" }, { 79, "Numpad 1" }, { 80, "Numpad 2" }, { 81, "Numpad 3" }, { 82, "Numpad 0" },
			{ 256, "Left Mouse" }, { 257, "Right Mouse" }, { 258, "Middle Mouse" }, { 259, "Mouse 4" }, { 260, "Mouse 5" }, { 261, "Mouse 6" },
			{ 262, "Mouse 7" }, { 263, "Mouse 8" }, { 264, "Wheel Up" }, { 265, "Wheel Down" },
			{ 266, "D-Pad Up" }, { 267, "D-Pad Down" }, { 268, "D-Pad Left" }, { 269, "D-Pad Right" }, { 270, "Start" }, { 271, "Back" },
			{ 272, "Left Stick" }, { 273, "Right Stick" }, { 274, "Left Bumper" }, { 275, "Right Bumper" }, { 276, "Gamepad A" },
			{ 277, "Gamepad B" }, { 278, "Gamepad X" }, { 279, "Gamepad Y" }, { 280, "Left Trigger" }, { 281, "Right Trigger" },
		};
		if (a_code == 0) return "";
		if (const auto it = names.find(a_code); it != names.end()) return it->second;
		static const char* row1 = "1234567890";
		if (a_code >= 2 && a_code <= 11) return std::string("key ") + row1[a_code - 2];
		if (a_code >= 59 && a_code <= 68) return "F" + std::to_string(a_code - 58);
		if (a_code == 87 || a_code == 88) return "F" + std::to_string(a_code - 76);
		static const std::map<std::uint32_t, char> letters = { { 16, 'Q' }, { 17, 'W' }, { 18, 'E' }, { 19, 'R' }, { 20, 'T' }, { 21, 'Y' },
			{ 22, 'U' }, { 23, 'I' }, { 24, 'O' }, { 25, 'P' }, { 30, 'A' }, { 31, 'S' }, { 32, 'D' }, { 33, 'F' }, { 34, 'G' }, { 35, 'H' },
			{ 36, 'J' }, { 37, 'K' }, { 38, 'L' }, { 44, 'Z' }, { 45, 'X' }, { 46, 'C' }, { 47, 'V' }, { 48, 'B' }, { 49, 'N' }, { 50, 'M' } };
		if (const auto it = letters.find(a_code); it != letters.end()) return std::string(1, it->second);
		return "key " + std::to_string(a_code);
	}

	bool ReviewNotesEnabled()
	{
		std::scoped_lock l(g_pageLock);
		return g_page.reviewNotes;
	}

	json PageSettings()
	{
		const auto key = GetSettings().cursorKey.load();
		std::scoped_lock l(g_pageLock);
		const auto& p = g_page;
		return json{ { "portraits", p.portraits }, { "psize", p.psize }, { "size", std::string(1, "sml"[p.size]) }, { "textBg", p.textBg },
			{ "offerReplay", p.offerReplay }, { "labels", p.labels == 0 ? json(nullptr) : json(p.labels == 1) }, { "lang", p.lang }, { "starts", p.starts },
			{ "cursorKey", key }, { "cursorKeyName", KeyName(key) }, { "reviewNotes", p.reviewNotes }, { "reviewKey", p.reviewKey }, { "focusKey", p.focusKey }, { "viewKey", p.viewKey } };
	}

	std::pair<std::string, std::string> StoryKeys()
	{
		std::scoped_lock l(g_pageLock);
		return { g_page.viewKey, g_page.focusKey };
	}

	bool SetPageSettings(const json& a_patch, std::string& a_err)
	{
		if (!a_patch.is_object()) {
			a_err = "settings: an object is needed";
			return false;
		}
		struct Write
		{
			std::string id;
			int         value;
			bool        isBool;
		};
		std::vector<Write> writes;
		auto num = [&](const char* a_k, int a_lo, int a_hi, int& a_out) {
			if (!a_patch.contains(a_k) || !a_patch[a_k].is_number()) return false;
			a_out = std::clamp(a_patch[a_k].get<int>(), a_lo, a_hi);
			return true;
		};
		{
			std::scoped_lock l(g_pageLock);
			auto& p = g_page;
			int   v = 0;
			if (a_patch.contains("portraits") && a_patch["portraits"].is_boolean() && a_patch["portraits"].get<bool>() != p.portraits) {
				p.portraits = a_patch["portraits"].get<bool>();
				writes.push_back({ "bPortraits:Overlay", p.portraits, true });
			}
			if (num("psize", 30, 100, v) && v != p.psize) {
				p.psize = v;
				writes.push_back({ "iPortraitSize:Overlay", v, false });
			}
			if (a_patch.contains("size") && a_patch["size"].is_string()) {
				const auto s = a_patch["size"].get<std::string>();
				const int  i = s == "s" ? 0 : s == "l" ? 2 : 1;
				if (i != p.size) {
					p.size = i;
					writes.push_back({ "iTextSize:Overlay", i, false });
				}
			}
			if (a_patch.contains("textBg") && a_patch["textBg"].is_boolean() && a_patch["textBg"].get<bool>() != p.textBg) {
				p.textBg = a_patch["textBg"].get<bool>();
				writes.push_back({ "bTextBackground:Overlay", p.textBg, true });
			}
			if (a_patch.contains("offerReplay") && a_patch["offerReplay"].is_boolean() && a_patch["offerReplay"].get<bool>() != p.offerReplay) {
				p.offerReplay = a_patch["offerReplay"].get<bool>();
				writes.push_back({ "bOfferReplay:Overlay", p.offerReplay, true });
			}
			if (a_patch.contains("labels")) {
				const auto& j = a_patch["labels"];
				const int   i = j.is_boolean() ? (j.get<bool>() ? 1 : 2) : 0;
				if (i != p.labels) {
					p.labels = i;
					writes.push_back({ "iLabels:Overlay", i, false });
				}
			}
			if (a_patch.contains("lang") && a_patch["lang"].is_string()) {
				const auto code = a_patch["lang"].get<std::string>();
				if (!OverlayLanguage::IsCode(code)) {
					a_err = "settings: expected 'auto' or a two-letter language code";
				} else if (code != p.lang) {
					const auto path = GameRelative(kLanguageFile);
					if (!OverlayLanguage::Save(path, code)) {
						a_err = "settings: could not save the dialogue language";
					} else {
						p.lang = code;
						if (const auto index = OverlayLanguage::McmIndex(code); index >= 0)
							writes.push_back({ "iLanguage:Overlay", index, false });
					}
				}
			}
			if (const auto notes = a_patch.find("reviewNotes"); notes != a_patch.end() && notes->is_boolean() && *notes != p.reviewNotes) {
				if (WriteIni("Overlay", "bReviewNotes", notes->get<bool>() ? "1" : "0")) p.reviewNotes = notes->get<bool>();
				else a_err = "settings: could not save Review notes";
			}
			if (const auto key = a_patch.find("reviewKey"); key != a_patch.end() && key->is_string() && *key != p.reviewKey) {
				const auto code = key->get<std::string>();
				if (!ReviewKeyValid(code) || !WriteIni("Overlay", "sReviewKey", code)) a_err = "settings: could not save the Review notes hotkey";
				else p.reviewKey = code;
			}
			if (const auto key = a_patch.find("focusKey"); key != a_patch.end() && key->is_string() && *key != p.focusKey) {
				const auto code = key->get<std::string>();
				if (!ReviewKeyValid(code) || !WriteIni("Overlay", "sFocusKey", code)) a_err = "settings: could not save the focus key";
				else p.focusKey = code;
			}
			if (const auto key = a_patch.find("viewKey"); key != a_patch.end() && key->is_string() && *key != p.viewKey) {
				const auto code = key->get<std::string>();
				if (!ReviewKeyValid(code) || !WriteIni("Overlay", "sViewKey", code)) a_err = "settings: could not save the camera key";
				else p.viewKey = code;
			}
			if (num("starts", 0, 1000, v) && v != p.starts) {
				p.starts = v;
				writes.push_back({ "iSceneStarts:Overlay", v, false });
			}
		}
		for (const auto& w : writes) Save(w.id, w.value, w.isBool);
		return a_err.empty();
	}

	bool ApplyMcmSetting(const std::string& a_id, const std::string& a_value)
	{
		const auto key = a_id.substr(0, a_id.find(':'));
		const bool changed = Apply(key, a_value);
		if (!changed) return false;
		logger::info("settings: MCM {} = {}", a_id, a_value);
		if (Lower(key) == "iloglevel") ApplyLogLevel();
		if (View::Ready()) View::Send(json{ { "type", "settings" }, { "data", PageSettings() } }.dump());
		return true;
	}

	void LoadSettings()
	{
		ReadAll();
	}

	void ReloadSettings(const char* a_why)
	{
		const auto before = PageSettings();
		ReadAll();
		ApplyLogLevel();
		logger::info("settings: reloaded ({})", a_why);
		if (const auto now = PageSettings(); now != before && View::Ready()) View::Send(json{ { "type", "settings" }, { "data", now } }.dump());
	}
}
