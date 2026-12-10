// The player's camera across OStim's furniture moves.
//
// OStim's ChangeFurniture (a chain's `then`, or the player picking furniture in OStim's menus) ends and restarts its
// scene camera mode around the move (OStim NG Core/Thread/ThreadFurniture.cpp: GameCamera::endSceneMode, then
// startSceneMode). With its Improved Camera support that forces first person and back to third person, so the
// third-person zoom comes back at its closest: the view sits at the player's head (black or blurred), and a camera mod
// that set the zoom once when it started filming (Cinematic OStim Camera) never takes the camera back. OStim then sends
// `ostim_furniturechanged` (thread id as its number).
//
// So while the player's scene runs, the zoom is read on every poll tick; a reading kept two ticks in a row is the
// camera as it is. When the player's thread changes furniture, for a few seconds the camera is put back to that: third
// person if it was, and its zoom. Nothing is done when the zoom didn't change (OStim's own camera without a camera
// mod, OStim's free camera), so it is harmless with any camera mod or none. No other mod's settings are touched.

#include "Settings.h"
#include "Camera.h"
#include "Scene.h"

namespace OSV::Camera
{
	namespace
	{
		struct View
		{
			bool  valid = false;
			float target = 0.0f;    // ThirdPersonState::targetZoomOffset
			float current = 0.0f;   // ThirdPersonState::currentZoomOffset
		};

		constexpr float kTolerance = 0.01f;
		constexpr auto  kHold = std::chrono::milliseconds(3000);   // after the move: how long the view is held
		constexpr auto  kStep = std::chrono::milliseconds(50);

		View                       g_last;        // the last reading (game thread)
		View                       g_kept;        // a reading seen twice in a row: the camera as it is (game thread)
		std::atomic<std::uint32_t> g_thread{ 0 };
		std::atomic<bool>          g_running{ false };
		std::atomic<std::uint64_t> g_holdSeq{ 0 };
		std::atomic<bool>          g_holding{ false };   // set by the event sink at once (any thread): no reading is kept meanwhile

		RE::ThirdPersonState* ThirdPerson(RE::PlayerCamera* a_cam)
		{
			if (!a_cam || !a_cam->currentState || a_cam->currentState->id != RE::CameraState::kThirdPerson) return nullptr;
			return static_cast<RE::ThirdPersonState*>(a_cam->currentState.get());
		}

		View Read()
		{
			View v;
			if (const auto tp = ThirdPerson(RE::PlayerCamera::GetSingleton())) v = { true, tp->targetZoomOffset, tp->currentZoomOffset };
			return v;
		}

		bool Same(const View& a, const View& b) { return a.valid == b.valid && std::abs(a.target - b.target) <= kTolerance; }

		const char* StateName(RE::PlayerCamera* a_cam)
		{
			if (!a_cam || !a_cam->currentState) return "none";
			switch (a_cam->currentState->id) {
			case RE::CameraState::kFirstPerson: return "first person";
			case RE::CameraState::kFree: return "free camera";
			case RE::CameraState::kThirdPerson: return "third person";
			case RE::CameraState::kFurniture: return "furniture";
			case RE::CameraState::kAnimated: return "animated";
			case RE::CameraState::kTween: return "tween";
			case RE::CameraState::kPCTransition: return "transition";
			default: return "other";
			}
		}

		// one step of the hold (game thread); the steps run for kHold after the move
		void HoldStep(std::uint64_t a_seq, std::chrono::steady_clock::time_point a_until, int a_fixes)
		{
			if (g_holdSeq.load() != a_seq) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			const auto kept = g_kept;
			if (!g_running.load() || !kept.valid || !cam || std::chrono::steady_clock::now() >= a_until) {
				if (a_fixes) logger::info("camera: held after the furniture change ({} fix(es)); now {}, zoom {:.2f}", a_fixes, StateName(cam), Read().target);
				g_holding = false;
				g_last = Read();
				return;
			}
			if (cam->IsInFirstPerson() && !cam->IsInFreeCameraMode()) {
				logger::info("camera: the furniture change left first person; back to third person");
				cam->ForceThirdPerson();
				++a_fixes;
			} else if (const auto tp = ThirdPerson(cam); tp && std::abs(tp->targetZoomOffset - kept.target) > kTolerance) {
				logger::info("camera: the furniture change set the zoom to {:.2f} (was {:.2f}); put back", tp->targetZoomOffset, kept.target);
				tp->targetZoomOffset = kept.target;
				tp->currentZoomOffset = kept.current;
				++a_fixes;
			}
			std::thread([a_seq, a_until, a_fixes]() {
				std::this_thread::sleep_for(kStep);
				SKSE::GetTaskInterface()->AddTask([a_seq, a_until, a_fixes]() { HoldStep(a_seq, a_until, a_fixes); });
			}).detach();
		}

		class Sink : public RE::BSTEventSink<SKSE::ModCallbackEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* a_event, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override
			{
				// OStim sends it from its fade thread, right after restarting its scene camera: hold at once, act on the game thread
				if (!a_event || a_event->eventName != "ostim_furniturechanged") return RE::BSEventNotifyControl::kContinue;
				const auto thread = static_cast<std::uint32_t>(a_event->numArg);
				if (!g_running.load() || thread != g_thread.load()) return RE::BSEventNotifyControl::kContinue;
				g_holding = true;
				const auto seq = ++g_holdSeq;
				SKSE::GetTaskInterface()->AddTask([seq, thread]() {
					const auto cam = RE::PlayerCamera::GetSingleton();
					const auto kept = g_kept;
					const auto now = Read();
					logger::info("camera: thread {} changed furniture; before: {}, now: {} ({}{})", thread,
						kept.valid ? fmt::format("third person, zoom {:.2f}", kept.target) : std::string("not third person"), StateName(cam),
						now.valid ? fmt::format("zoom {:.2f}", now.target) : std::string("no zoom"), cam && cam->IsInFreeCameraMode() ? ", free camera" : "");
					HoldStep(seq, std::chrono::steady_clock::now() + kHold, 0);
				});
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	// ---------------------------------------------------------------- watch stories (the thread holds only NPCs)
	//
	// OStim starts its scene camera (Thread::Thread: GameCamera::startSceneMode, FOV, free camera speed) and Cinematic OStim
	// Camera films only for the player's thread. A watch story's thread is an NPC thread, so OStim VN does for it what
	// those do for a player thread:
	//  1. Cinematic OStim Camera (CinematicOStimCamera.dll) has a "Watch" path for scenes the player isn't in: its Watch
	//     key calls the DLL's Papyrus native CinematicOStimCamera.WatchToggle, which films the scene most in front of
	//     the player within its iWatchRange (COC_KeyAlias registers every OStim NPC thread it hears about). We press that
	//     "key" for the story's thread and check CinematicOStimCamera.WatchedScene("OStim") until it is this thread.
	//  2. Without that mod (or when the player picks it): OStim's own scene mode as GameCamera.cpp writes it: Improved
	//     Camera's forced third person, or its free camera (OStim's MCM "free camera"), and OStim's FOV, all put back
	//     by WatchEnd. OStim's MCM values are read from OStim.esp's globals (OStim NG MCM/MCMTable.h).
	// The camera is put back on every ending (leave, interrupt, the thread ending, join, a load); on a join the
	// cinematic camera starts again on the player's scene, and OStim's own mode is ended first (the new player thread
	// starts it again; two toggles of the free camera would turn it off).
	namespace
	{
		enum class WMode { None, Cinematic, OStim };
		WMode         g_wmode = WMode::None;
		std::uint32_t g_wthread = 0;
		std::uint64_t g_wseq = 0;       // bumps on every begin and end: a late answer for an old watch is dropped
		bool          g_wtoggled = false;   // WatchToggle was sent for this watch
		bool          g_wrejoin = false;    // the cinematic camera filmed the watch that just joined the player
		int           g_watchSetting = 0;
		std::uint64_t g_playerSceneSeq = 0;
		struct ThirdPersonView
		{
			float targetZoom, currentZoom, savedZoom, pitchZoom, targetYaw, currentYaw;
			RE::NiPoint2 freeRotation;
			bool freeRotationEnabled;
		};

		struct CameraSettings
		{
			std::optional<float> fovBefore;
			std::optional<float> freeSpeedBefore;
		};
		CameraSettings g_handedOffSettings;

		struct WatchCameraChanges
		{
			CameraSettings settings;
			std::optional<RE::NiPoint3> angleBefore;
			std::optional<ThirdPersonView> thirdBefore;
			std::optional<RE::BSTPoint2<float>> freeRotationBefore;
			RE::NiPoint3 freePositionBefore;
			RE::BSTSmartPointer<RE::TESCameraState> originalState;
			bool enabledPovScript = false;
			bool disabledPovSwitch = false;
			bool enteredFreeCamera = false;
			bool pushedFreeContext = false;
		};
		WatchCameraChanges g_watchChanges;
		constexpr auto kPovSwitch = RE::UserEvents::USER_EVENT_FLAG::kPOVSwitch;
		constexpr auto kFreeCameraContext = RE::ControlMap::InputContextID::kTFCMode;

		constexpr RE::FormID kOStimFreeCam = 0xDDE, kOStimFreeCamSpeed = 0xDDF, kOStimFreeCamFov = 0xDE0, kOStimImproved = 0xDE6;

		float OStimGlobal(RE::FormID a_id)
		{
			const auto dh = RE::TESDataHandler::GetSingleton();
			const auto g = dh ? dh->LookupForm<RE::TESGlobal>(a_id, "OStim.esp") : nullptr;
			return g ? g->value : 0.0f;
		}

		bool CocLoaded() { return GetModuleHandleW(L"CinematicOStimCamera.dll") != nullptr; }

		RE::ThirdPersonState* ThirdPersonSlot(RE::PlayerCamera* a_cam)
		{
			return static_cast<RE::ThirdPersonState*>(a_cam->GetRuntimeData().cameraStates[RE::CameraState::kThirdPerson].get());
		}

		void SaveWatchView(RE::PlayerCamera* a_cam)
		{
			g_watchChanges.originalState = a_cam->currentState;
			if (const auto pc = RE::PlayerCharacter::GetSingleton()) g_watchChanges.angleBefore = pc->GetAngle();
			if (const auto tp = ThirdPersonSlot(a_cam))
				g_watchChanges.thirdBefore = ThirdPersonView{ tp->targetZoomOffset, tp->currentZoomOffset, tp->savedZoomOffset,
					tp->pitchZoomOffset, tp->targetYaw, tp->currentYaw, tp->freeRotation, tp->freeRotationEnabled };
		}

		void AimAtCast(RE::PlayerCamera* a_cam)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return;
			RE::NiPoint3 target{};
			float count = 0.0f;
			for (const auto actor : Scene::Actors()) {
				auto point = actor->GetPosition();
				// Use the animated torso when available (including seated and lying actors).
				const auto root = actor->Get3D();
				const auto chest = root ? root->GetObjectByName("NPC Spine2 [Spn2]") : nullptr;
				if (chest) point = chest->world.translate;
				else point.z += actor->GetHeight() * 0.5f;
				target += point;
				count += 1.0f;
			}
			if (count == 0.0f) return;
			target /= count;
			const auto free = a_cam->IsInFreeCameraMode() ? static_cast<RE::FreeCameraState*>(a_cam->currentState.get()) : nullptr;
			auto origin = free ? free->translation : pc->GetPosition();
			if (!free) origin.z += pc->GetHeight() * 0.9f;
			const auto offset = target - origin;
			const auto planar = std::hypot(offset.x, offset.y);
			if (planar < 1.0f) return;   // no stable heading if the player is on top of the cast
			const float pitch = std::atan2(-offset.z, planar);
			const float yaw = std::atan2(offset.x, offset.y);
			if (free) {
				if (!g_watchChanges.enteredFreeCamera) {
					g_watchChanges.freeRotationBefore = free->rotation;
					g_watchChanges.freePositionBefore = free->translation;
				}
				free->rotation.x = pitch;
				free->rotation.y = yaw;
			} else if (a_cam->IsInFirstPerson() || a_cam->IsInThirdPerson()) {
				if (const auto tp = ThirdPerson(a_cam)) tp->freeRotation = {};
				pc->SetAngle({ pitch, pc->GetAngleY(), yaw });
			}
		}

		void PlayerViewBegin()
		{
			if (REL::Module::IsVR()) return;
			if (const auto cam = RE::PlayerCamera::GetSingleton()) {
				SaveWatchView(cam);
				AimAtCast(cam);
			}
		}

		class IntCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit IntCallback(std::function<void(bool, int)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				const bool ok = a_result.IsInt() || a_result.IsBool();
				const int  v = a_result.IsInt() ? a_result.GetSInt() : a_result.IsBool() ? (a_result.GetBool() ? 1 : 0) : 0;
				SKSE::GetTaskInterface()->AddTask([then = _then, ok, v]() { then(ok, v); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(bool, int)> _then;
		};

		void After(int a_ms, std::function<void()> a_fn)
		{
			std::thread([a_ms, fn = std::move(a_fn)]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
				SKSE::GetTaskInterface()->AddTask(fn);
			}).detach();
		}

		// CinematicOStimCamera's natives. Each only records a request; the camera acts on its next frame.
		void CocWatchedScene(std::function<void(bool, int)> a_then)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new IntCallback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(RE::BSFixedString("OStim"));
			if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", "WatchedScene", args, cb)) {
				logger::warn("camera: CinematicOStimCamera.WatchedScene could not be called (its scripts?)");
				cb->operator()(RE::BSScript::Variable{});   // answers "not ok" on the game thread
			}
		}
		void CocVoid(const char* a_fn)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			const auto args = RE::MakeFunctionArguments();
			if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", a_fn, args, none)) logger::warn("camera: CinematicOStimCamera.{} could not be called", a_fn);
		}

		// OStim's scene camera and FOV, with ownership tracked for each change.
		void OStimBegin(std::uint64_t a_seq)
		{
			const auto cam = RE::PlayerCamera::GetSingleton();
			const auto controls = RE::PlayerControls::GetSingleton();
			if (!cam || !controls || REL::Module::IsVR()) return;
			const bool improved = OStimGlobal(kOStimImproved) != 0.0f;
			const bool freeCam = OStimGlobal(kOStimFreeCam) != 0.0f;
			const auto fov = static_cast<float>(static_cast<int>(OStimGlobal(kOStimFreeCamFov)));
			g_wmode = WMode::OStim;
			SaveWatchView(cam);
			if (improved && !controls->data.povScriptMode) {
				controls->data.povScriptMode = true;
				g_watchChanges.enabledPovScript = true;
			}
			if (!cam->IsInFreeCameraMode() && (freeCam || improved)) {
				if (!freeCam) {
					cam->ForceFirstPerson();
					if (const auto map = RE::ControlMap::GetSingleton(); map && map->IsPOVSwitchControlsEnabled()) {
						map->GetRuntimeData().enabledControls.reset(kPovSwitch);
						g_watchChanges.disabledPovSwitch = true;
					}
				}
				cam->ForceThirdPerson();
				if (freeCam) {
					After(250, [a_seq]() {
						if (g_wseq != a_seq || g_wmode != WMode::OStim) return;
						const auto camera = RE::PlayerCamera::GetSingleton();
						if (!camera || camera->IsInFreeCameraMode()) return;
						camera->ToggleFreeCameraMode(false);
						g_watchChanges.enteredFreeCamera = camera->IsInFreeCameraMode();
						if (const auto map = RE::ControlMap::GetSingleton(); map && g_watchChanges.enteredFreeCamera) {
							map->PushInputContext(kFreeCameraContext);
							g_watchChanges.pushedFreeContext = true;
						}
						AimAtCast(camera);
					});
				}
			}
			if (!freeCam || cam->IsInFreeCameraMode()) AimAtCast(cam);
			if (freeCam) {
				const auto value = OStimGlobal(kOStimFreeCamSpeed);
				if (const auto speed = RE::GetINISetting("fFreeCameraTranslationSpeed:Camera"); speed && value > 0.0f && speed->data.f != value) {
					g_watchChanges.settings.freeSpeedBefore = speed->data.f;
					speed->data.f = value;
				}
			}
			if (fov > 0.0f && cam->GetRuntimeData2().worldFOV != fov) {
				g_watchChanges.settings.fovBefore = cam->GetRuntimeData2().worldFOV;
				cam->GetRuntimeData2().worldFOV = fov;
			}
			logger::info("camera: watch: OStim's scene camera ({}{}, FOV {})", freeCam ? "free camera" : improved ? "Improved Camera third person" : "the player's own view",
				improved ? ", Improved Camera on" : "", cam->GetRuntimeData2().worldFOV);
		}

		void RestoreSettings(const CameraSettings& a_settings)
		{
			if (a_settings.fovBefore) {
				if (const auto cam = RE::PlayerCamera::GetSingleton()) cam->GetRuntimeData2().worldFOV = *a_settings.fovBefore;
			}
			if (a_settings.freeSpeedBefore) {
				if (const auto speed = RE::GetINISetting("fFreeCameraTranslationSpeed:Camera")) speed->data.f = *a_settings.freeSpeedBefore;
			}
		}

		void RestoreWatchView()
		{
			const auto changes = std::exchange(g_watchChanges, {});
			const auto map = RE::ControlMap::GetSingleton();
			if (const auto cam = RE::PlayerCamera::GetSingleton()) {
				if (changes.enteredFreeCamera && cam->IsInFreeCameraMode()) cam->ToggleFreeCameraMode(false);
				if (changes.originalState && cam->currentState != changes.originalState)
					cam->SetState(changes.originalState.get());
				if (changes.angleBefore) {
					if (const auto pc = RE::PlayerCharacter::GetSingleton()) pc->SetAngle(*changes.angleBefore);
				}
				if (changes.thirdBefore) {
					if (const auto tp = ThirdPersonSlot(cam)) {
						const auto& before = *changes.thirdBefore;
						tp->targetZoomOffset = before.targetZoom;
						tp->currentZoomOffset = before.currentZoom;
						tp->savedZoomOffset = before.savedZoom;
						tp->pitchZoomOffset = before.pitchZoom;
						tp->targetYaw = before.targetYaw;
						tp->currentYaw = before.currentYaw;
						tp->freeRotation = before.freeRotation;
						tp->freeRotationEnabled = before.freeRotationEnabled;
					}
				}
				if (changes.freeRotationBefore && cam->IsInFreeCameraMode()) {
					const auto free = static_cast<RE::FreeCameraState*>(cam->currentState.get());
					free->rotation = *changes.freeRotationBefore;
					free->translation = changes.freePositionBefore;
				}
			}
			RestoreSettings(changes.settings);
			if (map && changes.pushedFreeContext) map->PopInputContext(kFreeCameraContext);
			if (map && changes.disabledPovSwitch) map->GetRuntimeData().enabledControls.set(kPovSwitch);
			if (const auto controls = RE::PlayerControls::GetSingleton(); controls && changes.enabledPovScript) controls->data.povScriptMode = false;
		}

		// press the Watch "key" until the cinematic camera films this thread (it needs the thread registered, and the scene near)
		void CocTry(std::uint64_t a_seq, std::uint32_t a_thread, int a_attempt)
		{
			if (g_wseq != a_seq) return;
			CocWatchedScene([a_seq, a_thread, a_attempt](bool a_ok, int a_id) {
				if (g_wseq != a_seq) return;
				if (a_ok && a_id == static_cast<int>(a_thread)) {
					g_wmode = WMode::Cinematic;
					logger::info("camera: watch: Cinematic OStim Camera films thread {} (attempt {})", a_thread, a_attempt + 1);
					return;
				}
				if (a_attempt >= 6) {
					logger::warn("camera: watch: Cinematic OStim Camera did not start on thread {} ({} tries; WatchedScene {}): {}", a_thread, a_attempt, a_ok ? a_id : -2,
						g_watchSetting == 0 ? "OStim's scene camera instead" : "the player's own view");
					if (g_watchSetting == 0) OStimBegin(a_seq);
					else PlayerViewBegin();
					return;
				}
				g_wtoggled = true;
				CocVoid("WatchToggle");   // films the scene most in front within its range; stops another one it was filming
				After(800, [a_seq, a_thread, a_attempt]() { CocTry(a_seq, a_thread, a_attempt + 1); });
			});
		}

		void CocStopIfFilming(std::uint64_t a_seq, std::uint32_t a_thread, int a_tries)
		{
			if (g_wseq != a_seq) return;
			CocWatchedScene([a_seq, a_thread, a_tries](bool a_ok, int a_id) {
				if (g_wseq != a_seq) return;
				if (a_ok && a_id == static_cast<int>(a_thread)) {
					CocVoid("WatchToggle");
					logger::info("camera: watch: Cinematic OStim Camera stopped on thread {}", a_thread);
				} else if (a_tries > 0) {
					After(800, [a_seq, a_thread, a_tries]() { CocStopIfFilming(a_seq, a_thread, a_tries - 1); });   // a request made just before may start a frame later
				}
			});
		}
	}

	void WatchBegin(std::uint32_t a_thread)
	{
		WatchEnd("a new watch");
		RestoreHandedOffSettings();   // binding a watch requires the player thread to be gone
		const auto seq = ++g_wseq;
		g_wthread = a_thread;
		g_wtoggled = false;
		g_wrejoin = false;
		const int  setting = g_watchSetting = GetSettings().watchCamera;
		const bool coc = CocLoaded();
		if (setting == 3) {
			PlayerViewBegin();
			logger::info("camera: watch: WatchCamera = off; aiming the player's own view");
		} else if (setting == 2 || (setting == 0 && !coc)) {
			OStimBegin(seq);
		} else if (!coc) {
			logger::warn("camera: watch: WatchCamera = cinematic, but Cinematic OStim Camera is not installed; the player's own view");
			PlayerViewBegin();
		} else {
			After(1500, [seq, a_thread]() { CocTry(seq, a_thread, 0); });   // its script registers the thread on OStim's start event
		}
	}

	void WatchEnd(const char* a_why, WatchExit a_exit)
	{
		const bool joining = a_exit == WatchExit::Join;
		const auto thread = std::exchange(g_wthread, 0u);
		if (!thread) {
			// Join may be refused after its camera teardown queued a stop. Clear the handoff without cancelling that stop.
			if (!joining) g_wrejoin = false;
			return;
		}
		++g_wseq;
		const auto mode = std::exchange(g_wmode, WMode::None);
		const bool toggled = std::exchange(g_wtoggled, false);
		g_wrejoin = joining && mode == WMode::Cinematic;
		if (a_exit == WatchExit::PlayerScene) {
			// OStim has already applied its scene camera by the time ThreadStarted arrives. It takes over any
			// active free-camera input context, and COC stops watching when the player's scene starts.
			if (!g_handedOffSettings.fovBefore) g_handedOffSettings.fovBefore = g_watchChanges.settings.fovBefore;
			if (!g_handedOffSettings.freeSpeedBefore) g_handedOffSettings.freeSpeedBefore = g_watchChanges.settings.freeSpeedBefore;
			g_watchChanges = {};
			logger::info("camera: watch ended ({}); handed off to the player scene", a_why);
			return;
		}
		RestoreWatchView();
		if (toggled) CocStopIfFilming(g_wseq, thread, 2);
		logger::info("camera: watch ended ({}): {}", a_why, mode == WMode::Cinematic ? "cinematic camera" : mode == WMode::OStim ? "OStim's scene camera put back" : "no camera of ours was on");
	}

	void RestoreHandedOffSettings()
	{
		const auto settings = std::exchange(g_handedOffSettings, {});
		if (!settings.fovBefore && !settings.freeSpeedBefore) return;
		RestoreSettings(settings);
		logger::info("camera: restored pre-watch settings after the player scene");
	}

	void RestoreAfterPlayerScene(std::function<bool()> a_isStillIdle)
	{
		if (!g_handedOffSettings.fovBefore && !g_handedOffSettings.freeSpeedBefore) return;
		// OStim closes the old player thread before its migration delay (500 ms by default).
		// A replacement can inherit the old thread's saved settings, so let it claim the camera first.
		constexpr int migrationGraceMs = 1500;
		After(migrationGraceMs, [isStillIdle = std::move(a_isStillIdle)]() {
			if (isStillIdle()) RestoreHandedOffSettings();
		});
	}

	void AfterJoin(RE::Actor* a_partner)
	{
		if (!std::exchange(g_wrejoin, false)) return;
		if (!a_partner) return;
		const auto handle = a_partner->GetHandle();
		const auto watchSeq = g_wseq;
		const auto sceneSeq = g_playerSceneSeq;
		After(1500, [handle, watchSeq, sceneSeq]() {   // COC's auto start may film the player's scene already
			if (watchSeq != g_wseq || sceneSeq != g_playerSceneSeq) return;
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new IntCallback([handle, watchSeq, sceneSeq](bool a_ok, int a_active) {
				if (watchSeq != g_wseq || sceneSeq != g_playerSceneSeq) return;
				if (a_ok && a_active) {
					logger::info("camera: join: Cinematic OStim Camera already films the player's scene");
					return;
				}
				const auto partner = handle.get();
				if (!partner) return;
				const auto vm2 = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
				RE::Actor* actor = partner.get();
				const auto args = RE::MakeFunctionArguments(std::move(actor));
				if (!vm2 || !vm2->DispatchStaticCall("CinematicOStimCamera", "Start", args, none)) logger::warn("camera: join: CinematicOStimCamera.Start could not be called");
				else logger::info("camera: join: Cinematic OStim Camera started on the player's scene (as it filmed the watch)");
			}) };
			const auto args = RE::MakeFunctionArguments();
			if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", "IsActive", args, cb)) logger::warn("camera: join: CinematicOStimCamera.IsActive could not be called");
		});
	}

	std::string WatchState()
	{
		return g_wmode == WMode::Cinematic ? "cinematic" : g_wmode == WMode::OStim ? "ostim" : "none";
	}

	void Init()
	{
		static Sink sink;
		if (const auto src = SKSE::GetModCallbackEventSource()) {
			src->AddEventSink(&sink);
			logger::info("camera: watching OStim's furniture changes");
		}
	}

	void Tick(std::uint32_t a_thread)
	{
		if (!g_running.exchange(true) || g_thread.load() != a_thread) {
			g_thread = a_thread;
			g_last = g_kept = {};
		}
		if (g_holding.load()) return;
		const auto now = Read();
		if (Same(now, g_last)) g_kept = now;
		g_last = now;
	}

	void AfterPlayerSceneEnd(std::function<bool()> a_isStillIdle)
	{
		// after OStim's own end (its free camera toggle is a queued task) and its migration delay (500 ms by default)
		constexpr int kSettleMs = 1500;
		const auto seq = g_playerSceneSeq;
		After(kSettleMs, [seq, isStillIdle = std::move(a_isStillIdle)]() {
			if (seq != g_playerSceneSeq || g_wmode != WMode::None || !isStillIdle()) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam || !cam->IsInFreeCameraMode()) return;
			cam->ToggleFreeCameraMode(false);
			// the free camera's input context, when whoever turned it on pushed it (OStim does; the tfc command too)
			if (const auto map = RE::ControlMap::GetSingleton()) {
				const auto& stack = map->GetRuntimeData().contextPriorityStack;
				if (!stack.empty() && stack.back() == kFreeCameraContext) map->PopInputContext(kFreeCameraContext);
			}
			logger::info("camera: the player's scene ended and a free camera was still on {} ms later; back to the player's camera", kSettleMs);
		});
	}

	void SceneEnd()
	{
		++g_playerSceneSeq;
		g_running = false;
		++g_holdSeq;
		g_holding = false;
		g_last = g_kept = {};
	}
}
