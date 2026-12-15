#pragma once

namespace OSV
{
	// Settings.cpp. One source of truth: SKSE/Plugins/OStimVN.ini, then the MCM's files on top (MCM wins):
	// Data/MCM/Config/OStimVN/settings.ini (defaults), Data/MCM/Settings/OStimVN.ini (the player's values, MCM Helper).
	// Changed on the game thread only (the MCM's natives and the page's op queue there); cursorKey is read by the input hook.
	struct Settings
	{
		bool          enabled = true;       // show the overlay when the player's OStim scene starts
		bool          showAll = false;      // Show = all: every player scene gets the overlay; api (default): only threads started through OStim VN
		bool          cursor = true;        // take UI mode (no pause) while shown, so the page takes clicks
		std::atomic<std::uint32_t> cursorKey{ 56 };   // toggles the cursor while the overlay shows (SKSE key code: keyboard 1-255,
		                                              // mouse 256-265, gamepad 266-281); 0 = none. Default Left Alt, like OStim Prism
		std::uint32_t pollMs = 500;         // state refresh while a scene runs (speed, excitement, auto mode)
		std::string   page = "OStimVN/index.html";
		std::string   logLevel = "info";
		std::uint32_t webPort = 8790;       // the local web server (127.0.0.1 only): the Characters page and its API; 0 = off
		bool          followMe = true;
		// watch stories (NPC-only scenes the player watches, docs/api.md section 12): which camera films them:
		// 0 auto (Cinematic OStim Camera when installed, else OStim's own scene camera), 1 Cinematic OStim Camera only,
		// 2 OStim's scene camera (its free camera / Improved Camera / FOV settings), 3 the player's own view
		int           watchCamera = 0;
		std::uint32_t watchDistance = 3000;   // a watch story ends as "left" when the player is this far (game units) from the scene
		bool          privateBystanders = false;
		int           bystanderRadius = 1500;
		bool          devCommands = false;  // [Dev] Commands = 1: OSVTest and the VN automation hooks (Test.cpp)
		bool          skyrimNetMemory = true;   // a finished story tells SkyrimNet what happened (SkyrimNet.cpp; nothing without SkyrimNet)
		bool          skyrimNetAuto = true;     // ... with a generic line when the story has no "memory" of its own
		// [Dev] Testing = 1 (or the environment variable OSTIMVN_TESTING=1): an automated playtest. Nothing is written to
		// other mods' saved data (no SkyrimNet memories), whatever the settings above say.
		bool          devTesting = false;
		// Cinematic OStim Camera: a new shot this long after OStim VN's scene moves to another kind of pose (standing,
		// kneeling / sitting, lying), so the camera doesn't keep the old framing (Camera.cpp, Reframe; needs COC's CutNow)
		bool          cameraReframe = true;
		std::uint32_t cameraReframeMs = 500;
		// a POV (an actor's eyes, Pov.cpp) follows the action: it looks at the nearest partner's face and the contact area,
		// smoothed so it settles in about this long (PovAim.h); off: it looks where the head faces
		bool          povFocus = true;
		std::uint32_t povFocusSettleMs = 400;
		bool          hideHeadFirstPerson = true;   // Improved Camera's first person while the overlay shows: the player's head, hair, headgear hidden (Pov.cpp)
		bool          sceneWarmth = true;       // survival mods: the player doesn't get colder during OStim VN's scenes (Warmth.cpp)
		bool          questGiverMarkers = true;   // a small marker above NPCs who offer a [VN] start topic now (GiverMarkers.cpp)
		std::string   questGiverMarkerModel = "ostimvn\\heartmarker_spin.nif";   // a path under meshes; a vanilla glow when it isn't installed
	};
	Settings&   GetSettings();
	void        LoadSettings();
	std::string GameRelative(const std::string& a_rel);   // absolute path under the game folder (VFS-visible)
	// the overlay's own settings (the page's Settings panel = the MCM's "Overlay" page): { portraits, psize, size: "s"|"m"|"l",
	// textBg, offerReplay, labels: null (first scenes) | true | false, lang: "auto" | code, starts, cursorKey, cursorKeyName }. Any thread.
	json        PageSettings();
	// the page's camera key and focus key (KeyboardEvent codes, "KeyC" / "KeyV"). Any thread
	std::pair<std::string, std::string> StoryKeys();
	// the page changed some (op "settings"): kept, then saved where the MCM reads them (MCM Helper's
	// SetModSetting* when it and our MCM are installed, else Data/MCM/Settings/OStimVN.ini directly). Game thread.
	bool        SetPageSettings(const json& a_patch, std::string& a_err);
	void        ReloadSettings(const char* a_why);                              // read every file again, tell the page. Game thread
	bool        ApplyMcmSetting(const std::string& a_id, const std::string& a_value);   // "iTextSize:Overlay", "2": true when it changed. Game thread
	std::string KeyName(std::uint32_t a_code);                                 // "Left Alt", "Mouse 4", "Gamepad Y", "key 0x2A"
}
