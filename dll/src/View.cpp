// Magelight UI view: one fullscreen page, created hidden, shown while the player's OStim scene runs.
// While shown it holds UI mode WITHOUT pause: the cursor shows and the page takes clicks, the scene and the world
// keep running, other plugins still read the keyboard (OStim's keys), and a click on another Magelight view
// (OStim Prism) moves the keyboard there. Empty pixels pass the pointer through (content hit testing).
//
// Threads: JS listeners and DOM ready run on Magelight's page thread; they copy the call and post it to the game
// thread (PostGameTask). Mod events arrive on the game thread. Every Magelight function may be called from any thread.
// MagelightUI_API.h pulls in <Windows.h>, so it is included in this translation unit only.
#include "KeyCodes.h"
#include "Settings.h"
#include "View.h"
#include "Quests.h"
#include "Dispatcher.h"

#include "MagelightUI_API.h"

namespace OSV::View
{
	namespace
	{
		namespace ML = MAGELIGHT_API;

		constexpr const char*   kModId = "OStimVN";
		constexpr std::uint32_t kMinHost = ML::PackVersion(1, 9, 2);   // focus sharing (1.9.0) + content hit testing (1.9.2)

		const ML::MagelightApi4* g_api = nullptr;
		ML::ModId                g_mod = 0;
		ML::ViewId               g_view = 0;
		std::string              g_page;
		std::atomic<bool>        g_domReady{ false };
		std::atomic<bool>        g_shown{ false };
		std::atomic<bool>        g_cursor{ false };   // we asked for / hold UI mode for the shown page
		std::atomic<bool>        g_reviewDraft{ false };
		std::recursive_mutex     g_lock;

		bool Can(const char* a_cap) { return g_api && g_api->QueryCapability(a_cap) == 1; }

		std::string LastError()
		{
			const char* e = g_api && g_mod ? g_api->GetLastErrorMessage(g_mod) : nullptr;
			return e && *e ? std::string(e) : std::string("no detail");
		}

		const char* ResultName(ML::Result a_r)
		{
			switch (a_r) {
			case ML::Result::Ok: return "Ok";
			case ML::Result::HostAbsent: return "HostAbsent";
			case ML::Result::HostTooOld: return "HostTooOld";
			case ML::Result::NotReady: return "NotReady";
			case ML::Result::RenderDead: return "RenderDead";
			case ML::Result::InvalidView: return "InvalidView";
			case ML::Result::InvalidMod: return "InvalidMod";
			case ML::Result::FileNotFound: return "FileNotFound";
			case ML::Result::Busy: return "Busy";
			case ML::Result::Denied: return "Denied";
			case ML::Result::Unsupported: return "Unsupported";
			case ML::Result::InvalidArgument: return "InvalidArgument";
			case ML::Result::Internal: return "Internal";
			}
			return "?";
		}

		void Interop(const char* a_fn, const std::string& a_json)
		{
			if (g_api && g_view) g_api->InteropCall(g_view, a_fn, a_json.c_str());
		}

		bool ApplyPolledKeys()
		{
			if (!Can("polledKeys")) return false;
			// Both lists empty allows all keys. nullptr restores Magelight's keyboard filter.
			const ML::PolledKeysConfig all{ sizeof(ML::PolledKeysConfig) };
			const auto result = g_api->SetViewPolledKeys(g_view, g_reviewDraft.load() ? nullptr : &all);
			if (result == ML::Result::Ok) return true;
			logger::warn("view: SetViewPolledKeys failed ({})", ResultName(result));
			return false;
		}

		// ------------------------------------------------------------ cursor (UI mode without pause)
		void RequestCursor(const char* a_why)
		{
			if (g_cursor.load()) return;
			const auto configured = ApplyPolledKeys();
			const auto passthrough = !configured && !g_reviewDraft.load() && Can("polledKeys") ? ML::kUIModeFlagPassPolledKeys : 0u;
			const std::uint32_t flags = ML::kUIModeFlagNoTextEntry | ML::kUIModeFlagQueue | passthrough;
			if (Can("focusShare")) g_api->SetViewFocusSharing(g_view, ML::kFocusShareGive | ML::kFocusShareTake);
			g_cursor = true;
			const auto r = g_api->RequestUIMode(g_view, flags);
			if (r != ML::Result::Ok) {
				g_cursor = false;
				logger::warn("cursor ({}): RequestUIMode {} ({}); the page cannot take clicks", a_why, ResultName(r), LastError());
				return;
			}
			logger::info("cursor ({}): RequestUIMode(no pause, flags 0x{:X}) queued", a_why, flags);
		}

		void ReleaseCursor(const char* a_why)
		{
			if (!g_cursor.exchange(false)) return;
			if (Can("focusShare")) g_api->SetViewFocusSharing(g_view, 0);
			if (Can("uiModeCancel")) g_api->CancelUIModeRequest(g_mod);
			if (g_api->GetUIModeOwner() == g_mod) g_api->ReleaseUIMode(g_mod);   // also withdraws a queued request
			logger::info("cursor ({}): released", a_why);
		}

		void SendCursorState()
		{
			Interop("osv_event", json{ { "type", "cursor" }, { "data", { { "on", g_cursor.load() } } } }.dump());
		}

		// ------------------------------------------------------------ callbacks
		// The devtools companion asks this view for its displayed text and can press visible buttons.
		// Both SKSE messages are local to the game process. The page reply is dispatched on the game thread.
		constexpr std::uint32_t kPlaytestRequest = 0x4F535601;
		constexpr std::uint32_t kPlaytestReply = 0x4F535602;
		bool g_playtestBound = false;   // game thread only

		void PlaytestReply(void* a_user)
		{
			const std::unique_ptr<std::string> text(static_cast<std::string*>(a_user));
			SKSE::GetMessagingInterface()->Dispatch(kPlaytestReply, text->data(),
				static_cast<std::uint32_t>(text->size()), "SkyrimDevTools");
		}

		void OnPlaytestPageReply(ML::ViewId, const char* a_arg, void*)
		{
			if (!a_arg || std::char_traits<char>::length(a_arg) > 65536) return;
			auto* text = new std::string(a_arg);
			if (g_api->PostGameTask(&PlaytestReply, text) != ML::Result::Ok) delete text;
		}

		void OnPlaytestRequest(SKSE::MessagingInterface::Message* a_msg)
		{
			if (!g_playtestBound || !a_msg || a_msg->type != kPlaytestRequest || !a_msg->data || a_msg->dataLen > 8192) return;
			const auto start = static_cast<const char*>(a_msg->data);
			const auto request = json::parse(start, start + a_msg->dataLen, nullptr, false);
			if (!request.is_object() || !request.contains("request") || !request["request"].is_number_unsigned()) return;
			const auto actionField = request.find("action");
			if (actionField == request.end() || !actionField->is_string()) return;
			const auto& action = actionField->get_ref<const std::string&>();
			if (action != "read" && action != "pick" && action != "forward" && action != "view") return;
			const auto requestId = request["request"];
			const auto reply = [&](const char* a_reason, bool a_open) {
				PlaytestReply(new std::string(json{ { "request", requestId }, { "ok", action == "read" },
					{ "open", a_open }, { "reason", a_reason }, { "canForward", false }, { "choices", json::array() } }.dump()));
			};
			json data{ { "request", requestId }, { "action", action } };
			if (action == "pick") {
				const auto text = request.find("text");
				if (text == request.end() || !text->is_string()) return reply("invalid-choice-text", Owns());
				data["text"] = *text;
				if (const auto ordinal = request.find("ordinal"); ordinal != request.end()) {
					if (!ordinal->is_number_unsigned() || *ordinal == 0 ||
						ordinal->get<std::uint64_t>() > UINT32_MAX) return reply("invalid-choice-ordinal", Owns());
					data["ordinal"] = *ordinal;
				}
			}
			if (!Owns()) return reply("overlay-closed", false);
			const auto ui = RE::UI::GetSingleton();
			const bool modal = !ui || ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME) || ui->GameIsPaused();
			const bool cursor = g_cursor.load() && g_api->GetUIModeOwner() == g_mod &&
				(g_api->hostVersionNumber < 11000 || !Can("uiModeView") || g_api->GetUIModeView() == g_view);
			const char* blocked = modal ? "game-menu-open" : !cursor ? "overlay-has-no-cursor" : nullptr;
			if (blocked) {
				if (action != "read") return reply(blocked, true);
				data["blocked"] = blocked;
			}
			Interop("osv_event", json{ { "type", "playtestRequest" }, { "data", std::move(data) } }.dump());
		}

		void OnDomReady(ML::ViewId)
		{
			g_domReady = true;
			logger::info("view: DOM ready");
		}

		void RunPageCall(void* a_user)
		{
			std::unique_ptr<std::string> text(static_cast<std::string*>(a_user));
			Dispatcher::Handle(*text);
		}

		void OnJs(ML::ViewId, const char* a_arg, void*)
		{
			// copy now (the argument lives for this call only), run on the game thread
			auto* text = new std::string(a_arg ? a_arg : "");
			if (g_api->PostGameTask(&RunPageCall, text) != ML::Result::Ok) {
				logger::error("PostGameTask refused a page call");
				delete text;
			}
		}

		void OnEvent(const ML::EventData* a_ev, void*)
		{
			if (!a_ev) return;
			const char* detail = a_ev->detail ? a_ev->detail : "";
			switch (a_ev->type) {
			case ML::Event::UIModeEntered:
				logger::info("UI mode entered {}", detail);
				if (!g_shown.load() && g_api->GetUIModeOwner() == g_mod) {   // a queued grant after the scene ended
					logger::info("UI mode arrived with nothing shown; releasing");
					g_cursor = false;
					g_api->ReleaseUIMode(g_mod);
				}
				SendCursorState();
				break;
			case ML::Event::UIModeExited:
				if (g_cursor.exchange(false)) {
					logger::info("cursor: UI mode exited ({}); the page stays, the mouse goes back to the camera", detail);
				}
				SendCursorState();
				Quests::CancelMenu("UI mode exited");
				break;
			case ML::Event::UIModeRefused:
				if (g_cursor.exchange(false)) logger::warn("cursor refused ({})", detail);
				SendCursorState();
				break;
			case ML::Event::FocusDenied:
				logger::info("another Magelight mod ({}) asked for UI mode while we hold it", detail);
				break;
			case ML::Event::ViewLoadFailed:
				logger::error("view failed to load: {}", detail);
				break;
			case ML::Event::ConsoleMessage:
				if (a_ev->x >= 2) logger::warn("page console error (line {}): {}", a_ev->y, std::string_view(detail).substr(0, 1500));
				break;
			case ML::Event::RenderDead:
				logger::error("Magelight turned its overlay off for this session ({}); OStim VN is unavailable", detail);
				g_shown = false;
				g_cursor = false;
				g_reviewDraft = false;
				break;
			default:
				break;
			}
		}

		void OnHostLog(int a_level, const char* a_msg, void*)
		{
			if (!a_msg) return;
			if (a_level >= 2) logger::error("magelight: {}", a_msg);
			else if (a_level == 1) logger::warn("magelight: {}", a_msg);
			else logger::info("magelight: {}", a_msg);
		}

		// ------------------------------------------------------------ the cursor key (OStimVN.ini CursorKey / the MCM)
		// Like OStim Prism's ToggleFocus (default Left Alt = 56): while the overlay owns the scene, one press takes the
		// cursor, the next gives the mouse back to the camera. SKSE key codes: keyboard 1-255, mouse 256-265,
		// gamepad 266-281. The key is taken out of the game's input while it acts, so it does nothing else then.
		std::uint32_t SkseCode(const RE::ButtonEvent* a_b)
		{
			const auto id = a_b->GetIDCode();
			switch (a_b->GetDevice()) {
			case RE::INPUT_DEVICE::kKeyboard:
				return id;
			case RE::INPUT_DEVICE::kMouse:
				return 256 + id;
			case RE::INPUT_DEVICE::kGamepad:
				switch (id) {
				case 0x0001: return 266;   // d-pad up
				case 0x0002: return 267;
				case 0x0004: return 268;
				case 0x0008: return 269;
				case 0x0010: return 270;   // start
				case 0x0020: return 271;   // back
				case 0x0040: return 272;   // left stick
				case 0x0080: return 273;
				case 0x0100: return 274;   // left bumper
				case 0x0200: return 275;
				case 0x1000: return 276;   // A
				case 0x2000: return 277;   // B
				case 0x4000: return 278;   // X
				case 0x8000: return 279;   // Y
				case 0x0009: return 280;   // left trigger
				case 0x000A: return 281;   // right trigger
				default: return 0;
				}
			default:
				return 0;
			}
		}

		// The camera key (C) and the focus key (V) are the page's own hotkeys (panel.js), but the page hears the keyboard
		// only while it has the cursor, and never a DirectInput key. The game's input hears them always: each press goes
		// to the page as {type: "key", data: {code}} and the page acts on it once (a press it also heard itself counts
		// once). The keys stay in the game's input.
		void PassStoryKeys(RE::InputEvent* a_head)
		{
			if (!a_head || !Owns() || g_reviewDraft.load()) return;
			std::pair<std::string, std::string> keys;
			bool read = false;
			for (auto e = a_head; e; e = e->next) {
				const auto b = e->GetEventType() == RE::INPUT_EVENT_TYPE::kButton ? e->AsButtonEvent() : nullptr;
				if (!b || !b->IsDown() || b->GetDevice() != RE::INPUT_DEVICE::kKeyboard) continue;
				if (!read) keys = StoryKeys(), read = true;
				const auto code = b->GetIDCode();
				const char* what = code == DikOfCode(keys.first) ? "camera" : code == DikOfCode(keys.second) ? "focus" : nullptr;
				if (!what) continue;
				const auto& name = code == DikOfCode(keys.first) ? keys.first : keys.second;
				logger::info("input: {} key ({}) -> the page", what, name);
				Interop("osv_event", json{ { "type", "key" }, { "data", { { "code", name } } } }.dump());
			}
		}

		/** our key's events are taken out of the list (and the cursor toggles on its press); the rest stay in order */
		RE::InputEvent* TakeCursorKey(RE::InputEvent* a_head)
		{
			const auto key = GetSettings().cursorKey.load();
			if (!a_head || key == 0 || !Owns() || (g_reviewDraft.load() && g_cursor.load())) return a_head;
			RE::InputEvent* head = a_head;
			RE::InputEvent* prev = nullptr;
			for (auto e = a_head; e;) {
				const auto next = e->next;
				const auto b = e->GetEventType() == RE::INPUT_EVENT_TYPE::kButton ? e->AsButtonEvent() : nullptr;
				if (b && SkseCode(b) == key) {
					if (b->IsDown()) SetCursor(!g_cursor.load(), "cursor key");
					if (prev) prev->next = next;
					else head = next;
				} else {
					prev = e;
				}
				e = next;
			}
			return head;
		}

		// BSInputDeviceManager::PollInputDevices sends the frame's input events to every sink through one call
		// (the same hook point other plugins use: SE 67315 / AE 68617 + 0x7B, VR + 0x81). The call is checked before it
		// is patched; when it is not one, the key still toggles (a plain sink) but is not taken from the game.
		struct InputHook
		{
			static void Thunk(RE::BSTEventSource<RE::InputEvent*>* a_source, RE::InputEvent* const* a_events)
			{
				if (!a_events || !*a_events) return orig(a_source, a_events);
				PassStoryKeys(*a_events);
				RE::InputEvent* const head = TakeCursorKey(*a_events);
				if (head == *a_events) return orig(a_source, a_events);
				RE::InputEvent* const list[] = { head };   // the first event was ours (an empty list is a list holding nullptr)
				orig(a_source, list);
			}
			static inline REL::Relocation<decltype(Thunk)> orig;
		};
		bool g_hooked = false;

		class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
		{
		public:
			static KeySink* Get()
			{
				static KeySink s;
				return &s;
			}

			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				if (a_events) PassStoryKeys(*a_events);
				const auto key = GetSettings().cursorKey.load();
				if (!a_events || key == 0 || !Owns() || (g_reviewDraft.load() && g_cursor.load())) return RE::BSEventNotifyControl::kContinue;
				for (auto e = *a_events; e; e = e->next) {
					const auto b = e->GetEventType() == RE::INPUT_EVENT_TYPE::kButton ? e->AsButtonEvent() : nullptr;
					if (b && b->IsDown() && SkseCode(b) == key) SetCursor(!g_cursor.load(), "cursor key");
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	// ── "OStimVNMenu": an invisible game menu that is open while this overlay owns the scene, so OStim Prism (which
	// hides while any menu in its TrackedMenus list is open) steps aside. The override ini ships in a separate MO2 mod
	// ("OStim Prism - hides for OStim VN (Claude)"). No pause, no input, saving allowed.
	namespace
	{
		constexpr const char* kTrackMenu = "OStimVNMenu";
		std::atomic<bool>     g_trackOpen{ false };

		class TrackMenu : public RE::IMenu
		{
		public:
			TrackMenu()
			{
				menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
				depthPriority = RE::UI_DEPTH_PRIORITY::kHUD;
			}
			static RE::IMenu* Create() { return new TrackMenu(); }
		};
	}

	void SetOStimUi(bool a_ostim, const char* a_why)
	{
		const bool open = !a_ostim && g_shown.load();
		if (g_trackOpen.exchange(open) == open) return;
		if (const auto q = RE::UIMessageQueue::GetSingleton())
			q->AddMessage(kTrackMenu, open ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
		logger::info("{} {} ({})", kTrackMenu, open ? "open: OStim Prism steps aside" : "closed: OStim Prism may show", a_why);
	}

	void Init()
	{
		if (const auto ui = RE::UI::GetSingleton()) ui->Register(kTrackMenu, &TrackMenu::Create);
		g_api = ML::RequestApi4();
		if (!g_api) {
			logger::error("Magelight UI API v4 not available (Magelight.dll missing or too old); OStim VN is off");
			return;
		}
		logger::info("Magelight UI host {} ({})", g_api->hostVersion ? g_api->hostVersion : "?", g_api->hostVersionNumber);
		if (g_api->hostVersionNumber < kMinHost) {
			logger::error("Magelight UI {} is older than 1.9.2; OStim VN is off", g_api->hostVersion ? g_api->hostVersion : "?");
			g_api = nullptr;
			return;
		}
		ML::ModDesc md{};
		md.size = sizeof(ML::ModDesc);
		md.modId = kModId;
		md.displayName = "OStim VN";
		md.modVersion = ML::PackVersion(0, 1, 0);
		md.minHostVersion = kMinHost;
		md.callbackThread = ML::CallbackThread::GameThread;
		md.onEvent = &OnEvent;
		md.onLog = &OnHostLog;
		const auto r = g_api->RegisterMod(&md, &g_mod);
		if (r != ML::Result::Ok || !g_mod) {
			logger::error("Magelight RegisterMod: {}; OStim VN is off", ResultName(r));
			g_api = nullptr;
			return;
		}
		// The page reads portraits and the Characters page from our local web server (Web.cpp, 127.0.0.1). Magelight's
		// default (0.30.0+) is FileOnly: ask for loopback before the view loads (the policy applies on the next load).
		if (GetSettings().webPort && g_api->hostVersionNumber >= 2802)
			logger::info("SetNetworkPolicy(LoopbackOnly): {}", ResultName(g_api->SetNetworkPolicy(g_mod, ML::NetworkPolicy::LoopbackOnly)));

		g_page = GameRelative("Data/Magelight/OStimVN/views/" + GetSettings().page);
		ML::ViewDesc d{};
		d.size = sizeof(ML::ViewDesc);
		d.name = "main";
		d.htmlPath = g_page.c_str();
		d.anchor = ML::Anchor::TopLeft;
		d.fullscreen = true;
		d.clickThrough = false;
		d.startVisible = false;
		d.layer = ML::Layer::Panel;
		d.uiScale = 0.0f;
		d.onDomReady = &OnDomReady;
		const auto cr = g_api->CreateViewEx(g_mod, &d, &g_view);
		logger::info("CreateViewEx('{}') -> {} id {}", g_page, ResultName(cr), g_view);
		if (cr != ML::Result::Ok || !g_view) {
			logger::error("view not created: {}", LastError());
			g_view = 0;
			return;
		}
		logger::info("RegisterJSListenerEx('osv_call'): {}", ResultName(g_api->RegisterJSListenerEx(g_view, "osv_call", &OnJs, nullptr)));
		if (GetModuleHandleW(L"SkyrimDevTools.dll") || GetModuleHandleW(L"!SkyrimDevTools.dll")) {
			const auto messaging = SKSE::GetMessagingInterface();
			if (!messaging || !messaging->RegisterListener("SkyrimDevTools", &OnPlaytestRequest)) {
				logger::warn("Playtest bridge could not register the SkyrimDevTools listener");
			} else {
				const auto result = g_api->RegisterJSListenerEx(g_view, "osv_playtest_reply", &OnPlaytestPageReply, nullptr);
				g_playtestBound = result == ML::Result::Ok;
				if (!g_playtestBound) logger::warn("Playtest bridge could not bind its page reply: {}", ResultName(result));
			}
		}
		if (Can("hitTest")) {
			logger::info("SetViewHitTest(content): {}", ResultName(g_api->SetViewHitTest(g_view, ML::kHitTestContent)));
		}
	}

	void RegisterInput()
	{
		REL::Relocation<std::uintptr_t> call{ RELOCATION_ID(67315, 68617), REL::VariantOffset(0x7B, 0x7B, 0x81) };
		if (*reinterpret_cast<const std::uint8_t*>(call.address()) == 0xE8) {
			InputHook::orig = SKSE::GetTrampoline().write_call<5>(call.address(), InputHook::Thunk);
			g_hooked = true;
			logger::info("input: cursor key hook in (key {} = {})", GetSettings().cursorKey.load(), KeyName(GetSettings().cursorKey.load()));
		} else if (auto mgr = RE::BSInputDeviceManager::GetSingleton()) {
			mgr->AddEventSink(KeySink::Get());
			logger::warn("input: the input call is not where expected; the cursor key toggles but also reaches the game");
		}
	}

	bool Show(const char* a_why)
	{
		std::scoped_lock l(g_lock);
		if (!g_api || !g_view) return false;
		if (!g_shown.exchange(true)) {
			g_api->ShowView(g_view, true);
			logger::info("show ({})", a_why);
		}
		SetOStimUi(false, a_why);
		if (GetSettings().cursor) RequestCursor(a_why);
		return true;
	}

	void Hide(const char* a_why)
	{
		SetOStimUi(true, a_why);   // closes OStimVNMenu (the overlay no longer owns the scene)
		std::scoped_lock l(g_lock);
		if (!g_api || !g_view || !g_shown.exchange(false)) return;
		g_reviewDraft = false;
		ReleaseCursor(a_why);
		g_api->ShowView(g_view, false);
		logger::info("hide ({})", a_why);
	}

	bool Shown() { return g_shown.load(); }
	bool Owns() { return g_shown.load() && g_trackOpen.load(); }
	bool Ready() { return g_api && g_view; }
	bool CursorOn() { return g_cursor.load(); }

	void SetCursor(bool a_on, const char* a_why)
	{
		std::scoped_lock l(g_lock);
		if (!g_api || !g_view || !g_shown.load()) return;
		if (a_on) RequestCursor(a_why);
		else ReleaseCursor(a_why);
		SendCursorState();
	}

	void SetReviewDraft(bool a_on)
	{
		std::scoped_lock l(g_lock);
		if (!g_view || !g_shown.load() || g_reviewDraft.exchange(a_on) == a_on) return;
		ApplyPolledKeys();
	}

	void Send(const std::string& a_json) { Interop("osv_event", a_json); }

	void Reply(std::uint64_t a_id, bool a_ok, const json& a_data)
	{
		json j{ { "id", a_id }, { "ok", a_ok } };
		j[a_ok ? "data" : "error"] = a_data;
		Interop("osv_reply", j.dump());
	}
}
