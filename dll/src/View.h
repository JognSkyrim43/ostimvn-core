#pragma once

namespace OSV
{
	// Magelight view: created hidden at kDataLoaded, shown while the player's OStim scene runs.
	namespace View
	{
		void Init();
		void RegisterInput();
		bool Show(const char* a_why);
		void Hide(const char* a_why);
		bool Shown();
		bool Ready();   // Magelight is there and the view exists
		void SetCursor(bool a_on, const char* a_why);
		void SetReviewDraft(bool a_on);
		void SetOStimUi(bool a_ostim, const char* a_why);   // OStim's own UI (Prism) or this overlay: closes / opens OStimVNMenu
		bool Owns();                                         // shown, and not switched to OStim's own UI (the cursor key acts)
		bool CursorOn();
		void Send(const std::string& a_json);                          // osv_event(json): {type, data}
		void Reply(std::uint64_t a_id, bool a_ok, const json& a_data);  // osv_reply(json): {id, ok, data | error}
	}
}
