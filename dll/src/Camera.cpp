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
#include "Framing.h"
#include "FrameCheck.h"
#include "Pov.h"
#include "CameraZoom.h"
#include "Scene.h"
#include "Scenes.h"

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
		enum class WMode { None, Cinematic, OStim, Shoulder, Front };
		WMode         g_wmode = WMode::None;
		// a seated watch (SeatFocus): COC's scene owner as OStim VN set it, and whether the view before our shots is saved
		enum class CocOwner { None, Ours, OStim };
		CocOwner      g_cocOwner = CocOwner::None;
		bool          g_seated = false;
		bool          g_seatViewSaved = false;
		// OStim's free camera (its MCM "free camera", OStimUseFreeCam): OStim turns it on by itself 250 ms after the seat's
		// thread starts (GameCamera::startSceneMode). The seat's shot waits for that until this time, or OStim's toggle
		// turns ours off again: the W playtest's female saves showed the empty chair for the whole watch, 3 of 3.
		std::chrono::steady_clock::time_point g_seatFreeWait{};
		int           g_seatReentries = 0;   // the free camera turned back on after something turned it off (per focus)
		void SeatShot(bool a_front, std::uint32_t a_tried = 0, int a_force = -1, bool a_verify = true);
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

		// the third-person zoom (Improved Camera's first person switch) as it was before a watch changed it for COC
		struct ZoomView
		{
			float target, current, saved;
			bool  third;   // the camera was in third person then
		};

		struct CameraSettings
		{
			std::optional<float> fovBefore;
			std::optional<float> freeSpeedBefore;
			std::optional<ZoomView> zoomBefore;   // handed off only: put back after the player's scene (a join)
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

		void ApplyZoom(const ZoomView& a_zoom)
		{
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (const auto tp = cam ? ThirdPersonSlot(cam) : nullptr) {
				tp->targetZoomOffset = a_zoom.target;
				tp->currentZoomOffset = a_zoom.current;
				tp->savedZoomOffset = a_zoom.saved;
			}
		}

		void RestoreSettings(const CameraSettings& a_settings)
		{
			if (a_settings.zoomBefore) ApplyZoom(*a_settings.zoomBefore);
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
				// a free camera that was on before (OStim's own, for the seat's thread) is OStim's to end: setting it again
				// after OStim turned it off would leave the camera free without its controls
				if (changes.originalState && changes.originalState->id != RE::CameraState::kFree && cam->currentState != changes.originalState)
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

		// ---- Improved Camera's first person and COC's watch (CameraZoom.h)
		std::optional<ZoomView> g_zoomOrig;   // the player's zoom before this watch (noted before the seat starts)
		bool                    g_zoomSet = false;   // the zoom was changed for COC: put back at the end

		bool IcLoaded() { return GetModuleHandleW(L"ImprovedCameraSE.dll") != nullptr || GetModuleHandleW(L"ImprovedCamera.dll") != nullptr; }

		float MinZoom()
		{
			const auto s = RE::GetINISetting("fMinCurrentZoom:Camera");
			return s ? s->data.f : -0.2f;
		}

		void NoteZoom()
		{
			if (g_zoomOrig || REL::Module::IsVR()) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (const auto tp = cam ? ThirdPersonSlot(cam) : nullptr)
				g_zoomOrig = ZoomView{ tp->targetZoomOffset, tp->currentZoomOffset, tp->savedZoomOffset, cam->IsInThirdPerson() };
		}

		// before COC's watch is asked for: a zoom Improved Camera's first person lets go of. True when it changed now
		// (Improved Camera needs a moment to let go). Only in third person: from first person COC switches by itself.
		bool CocZoomReady()
		{
			if (REL::Module::IsVR() || !IcLoaded()) return false;
			const auto cam = RE::PlayerCamera::GetSingleton();
			const auto tp = ThirdPerson(cam);
			if (!tp || cam->IsInFreeCameraMode()) return false;
			NoteZoom();
			std::optional<float> own;
			if (g_zoomOrig && g_zoomOrig->third) own = g_zoomOrig->target;
			const auto zoom = detail::CocWatchZoom(tp->targetZoomOffset, tp->currentZoomOffset, MinZoom(), own);
			if (!zoom) return false;
			logger::info("camera: watch: the zoom ({:.2f}, saved {:.2f}) is under Improved Camera's first-person limit ({:.2f}); set to {:.2f} so Cinematic OStim Camera can film",
				tp->targetZoomOffset, tp->savedZoomOffset, MinZoom() + detail::kIcLimitOffset, *zoom);
			tp->targetZoomOffset = tp->currentZoomOffset = tp->savedZoomOffset = *zoom;
			g_zoomSet = true;
			return true;
		}

		// the watch ends: the player's own zoom back (after the player's scene, when one takes over)
		void CocZoomBack(bool a_handOff)
		{
			const auto orig = std::exchange(g_zoomOrig, std::nullopt);
			if (!std::exchange(g_zoomSet, false) || !orig) return;
			if (a_handOff) {
				g_handedOffSettings.zoomBefore = orig;
				return;
			}
			ApplyZoom(*orig);
			logger::info("camera: the player's zoom put back ({:.2f})", orig->target);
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
						g_seated ? "over the seated player's shoulder instead" : g_watchSetting == 0 ? "OStim's scene camera instead" : "the player's own view");
					if (g_seated) SeatShot(false);
					else if (g_watchSetting == 0) OStimBegin(a_seq);
					else PlayerViewBegin();
					return;
				}
				g_wtoggled = true;
				const auto toggle = [a_seq, a_thread, a_attempt]() {
					if (g_wseq != a_seq) return;
					CocVoid("WatchToggle");   // films the scene most in front within its range; stops another one it was filming
					After(800, [a_seq, a_thread, a_attempt]() { CocTry(a_seq, a_thread, a_attempt + 1); });
				};
				// COC's watch gives up at once while Improved Camera's first person holds the camera: zoom out first, wait
				if (CocZoomReady()) After(500, toggle);
				else toggle();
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

	// ---------------------------------------------------------------- a seated watch (SceneSeat.cpp)
	namespace
	{
		class DoneCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit DoneCallback(std::function<void(RE::BSScript::Variable)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([then = _then, r = std::move(a_result)]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(RE::BSScript::Variable)> _then;
		};

		// one of CinematicOStimCamera's natives; a_then runs on the game thread once it returned (in order: COC's natives
		// run on Papyrus threads at the same time, and a claim must not overtake the end before it)
		template <class... Args>
		void CocThen(const char* a_fn, std::function<void(RE::BSScript::Variable)> a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!a_then) a_then = [](RE::BSScript::Variable) {};
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new DoneCallback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);
			if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", a_fn, args, cb)) {
				logger::warn("camera: CinematicOStimCamera.{} could not be called", a_fn);
				cb->operator()(RE::BSScript::Variable{});
			}
		}

		// Cinematic OStim Camera films the watch, seated or not, whenever it is installed and WatchCamera is auto or cinematic:
		// OStim VN never switches it off (the user's rule, after the 07b werewolf watch showed our seat shots on auto). The
		// seat's own shots are only for WatchCamera ostim / off, or without COC.
		bool CocRoute()
		{
			const int setting = GetSettings().watchCamera;
			return CocLoaded() && (setting == 0 || setting == 1);
		}

		const char* OwnerName(CocOwner a_owner) { return a_owner == CocOwner::OStim ? "OStim" : "OStimVN"; }

		// gives COC's scene back (SceneEndedBy: COC stops filming the player's scene, and nobody owns it)
		void CocRelease(std::function<void()> a_then)
		{
			const auto owner = std::exchange(g_cocOwner, CocOwner::None);
			if (owner == CocOwner::None) {
				if (a_then) a_then();
				return;
			}
			CocThen("SceneEndedBy", [owner, then = std::move(a_then)](RE::BSScript::Variable) {
				logger::info("camera: seat: Cinematic OStim Camera's scene let go ({} owned it)", OwnerName(owner));
				if (then) then();
			}, RE::BSFixedString(OwnerName(owner)));
		}

		RE::NiPoint3 Bone(RE::Actor* a_actor, const char* a_node, float a_heightShare)
		{
			auto point = a_actor->GetPosition();
			const auto root = a_actor->Get3D();
			if (const auto node = root ? root->GetObjectByName(a_node) : nullptr) return node->world.translate;
			point.z += a_actor->GetHeight() * a_heightShare;
			return point;
		}

		float Wrap(float a_angle)
		{
			constexpr float kPi = 3.14159265f;
			while (a_angle > kPi) a_angle -= 2.0f * kPi;
			while (a_angle < -kPi) a_angle += 2.0f * kPi;
			return a_angle;
		}

		// ---- the main shot without COC: the free camera beside or above the seated player, aimed at the NPCs, at a spot
		// with a clear line of sight (a third-person orbit can't leave the player's back: in game the seated body and a
		// pillar hid the NPCs)
		bool IsCast(RE::Actor* a_actor)
		{
			for (const auto actor : Scene::Actors())
				if (actor == a_actor) return true;
			return false;
		}

		// one line through the Havok world (COC's LOS filter, src/Camera/Space.cpp). a_toCast: the line ends at the NPCs,
		// so a hit on one of them is a clear view and a hit on the player blocks it; other actors are looked past.
		// nullopt: no answer (no world, a failed pick)
		std::optional<bool> ClearLine(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, bool a_toCast)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto cell = pc ? pc->GetParentCell() : nullptr;
			const auto world = cell ? cell->GetbhkWorld() : nullptr;
			const float scale = RE::bhkWorld::GetWorldScale();
			if (!world || !std::isfinite(scale) || scale <= 0.0f) return std::nullopt;
			const auto delta = a_to - a_from;
			const float full = delta.Length();
			if (!std::isfinite(full)) return std::nullopt;
			if (full < 1.0f) return true;
			const auto unit = delta / full;
			float travelled = 0.0f;
			for (int i = 0; i < 8; ++i) {
				if (travelled >= full) return true;
				const auto from = a_from + unit * travelled;
				RE::bhkPickData pick{};
				pick.rayInput.from = RE::hkVector4{ from.x * scale, from.y * scale, from.z * scale, 0.0f };
				pick.rayInput.to = RE::hkVector4{ a_to.x * scale, a_to.y * scale, a_to.z * scale, 0.0f };
				pick.rayInput.filterInfo.filter = static_cast<std::uint32_t>(RE::COL_LAYER::kLOS) | (1u << 16);
				world->PickObject(pick);
				const float f = pick.rayOutput.hitFraction;
				if (pick.pickFailed || !std::isfinite(f) || f < 0.0f || f > 1.0f) return std::nullopt;
				if (!pick.rayOutput.HasHit()) return true;
				const auto ref = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable);
				const auto actor = ref ? ref->As<RE::Actor>() : nullptr;
				if (!actor) return false;   // a wall, a pillar, furniture
				if (a_toCast && actor->IsPlayerRef()) return false;
				if (a_toCast && IsCast(actor)) return true;
				travelled += (full - travelled) * f + 2.0f;   // past this actor, then on
			}
			return false;
		}

		bool EnterFreeCamera(RE::PlayerCamera* a_cam)
		{
			if (a_cam->IsInFreeCameraMode()) return true;
			a_cam->ToggleFreeCameraMode(false);
			if (!a_cam->IsInFreeCameraMode()) return false;
			g_watchChanges.enteredFreeCamera = true;
			if (const auto map = RE::ControlMap::GetSingleton()) {
				map->PushInputContext(kFreeCameraContext);
				g_watchChanges.pushedFreeContext = true;
			}
			return true;
		}

		void PlaceFree(RE::PlayerCamera* a_cam, const RE::NiPoint3& a_at, const RE::NiPoint3& a_look)
		{
			if (!a_cam->IsInFreeCameraMode()) return;
			const auto free = static_cast<RE::FreeCameraState*>(a_cam->currentState.get());
			const auto look = a_look - a_at;
			free->translation = a_at;
			free->rotation.x = std::atan2(-look.z, std::hypot(look.x, look.y));
			free->rotation.y = std::atan2(look.x, look.y);
		}

		// the spot for the main shot: the first with a clear line to the NPCs and every face clear of the others' bodies,
		// from near the player outwards; else the one with the most faces clear
		void SeatVerify(std::uint64_t a_seq, std::uint32_t a_tried, int a_used);
		constexpr int kSeatVerifyMs = 800;   // after the shot is placed (its placement repeats at 50 ms)
		constexpr int kSeatSpots = 5;        // spots looked at on screen per focus (the Y playtest's 07b: 3 were all covered)
		std::array<int, 32> g_seatScores{};   // per spot, what it showed on screen (Framing::OnScreen's score); -1 not looked at

		// a_tried: the spots already looked at (bits); a_force >= 0: that spot, a_verify: looked at on screen afterwards
		bool MainShotFree(RE::PlayerCamera* a_cam, const RE::NiPoint3& a_head, const RE::NiPoint3& a_cast, const RE::NiPoint3& a_dir, float a_planar,
			std::uint32_t a_tried, int a_force, bool a_verify)
		{
			struct Spot
			{
				const char*  name;
				RE::NiPoint3 at, look;
				bool         ok = true;   // a spot that doesn't apply here (too near to go a third of the way)
			};
			const RE::NiPoint3 right{ a_dir.y, -a_dir.x, 0.0f }, up{ 0.0f, 0.0f, 1.0f };
			const auto npcs = Scene::Actors();
			std::vector<Spot> spots{
				// at the seated player's eye level: from higher up the shot looks down on a pair lying on the floor
				{ "beside the right shoulder", a_head + a_dir * 25.0f + right * 45.0f + up * 12.0f, a_cast },
				{ "beside the left shoulder", a_head + a_dir * 25.0f - right * 45.0f + up * 12.0f, a_cast },
				{ "above the player", a_head + a_dir * 20.0f + up * 85.0f, a_cast },
				{ "behind and above the player", a_head - a_dir * 50.0f + right * 35.0f + up * 75.0f, a_cast },
				{ "a third of the way to them", a_head + a_dir * (a_planar * 0.35f) + right * 35.0f + up * 40.0f, a_cast, a_planar > 300.0f },
				{ "halfway to them", a_head + a_dir * (a_planar * 0.5f) - right * 35.0f + up * 45.0f, a_cast, a_planar > 300.0f },
				{ "near them", a_cast - a_dir * 200.0f + right * 50.0f + up * 20.0f, a_cast, a_planar > 450.0f },
			};
			// around the pair, each fitted so every head and hip is in frame (FrameCheck::FitShot): the Y playtest's 07b had the
			// werewolf's back over Brelyna from every spot on the player's side
			std::vector<FrameCheck::Vec> points;
			RE::NiPoint3 facing{};
			for (const auto a : npcs) {
				const auto head = Bone(a, "NPC Head [Head]", 0.85f);
				points.push_back({ head.x, head.y, head.z });
				points.push_back({ head.x, head.y, head.z + FrameCheck::kHeadTop });
				const auto hips = Bone(a, "NPC Pelvis [Pelv]", 0.5f);
				points.push_back({ hips.x, hips.y, hips.z });
				if (facing.Length() < 0.5f) facing = { std::sin(a->GetAngleZ()), std::cos(a->GetAngleZ()), 0.0f };   // the first NPC's
			}
			if (facing.Length() < 0.5f) facing = a_dir * -1.0f;
			const auto [tanH, tanV] = Framing::ViewTan();
			const auto around = [&](const char* a_name, RE::NiPoint3 a_way, float a_wide) {
				const auto fit = FrameCheck::FitShot(points, { a_way.x, a_way.y, a_way.z }, tanH, tanV, FrameCheck::kTextBox, 150.0f);
				const RE::NiPoint3 look{ fit.look.x, fit.look.y, fit.look.z };
				a_way /= std::max(a_way.Length(), 1e-3f);
				spots.push_back({ a_name, look + a_way * (fit.distance * a_wide), look, !points.empty() });
			};
			around("where the first NPC faces", facing + up * 0.25f, 1.0f);
			around("to the right of them", right + a_dir * -0.3f + up * 0.3f, 1.0f);
			around("to the left of them", right * -1.0f + a_dir * -0.3f + up * 0.3f, 1.0f);
			around("above them, looking down", a_dir * -0.35f + up * 1.0f, 1.0f);
			around("beyond them, looking back", a_dir + right * 0.25f + up * 0.3f, 1.0f);
			around("wide, where the first NPC faces", facing + up * 0.4f, 1.7f);
			if (!a_tried && a_force < 0) g_seatScores.fill(-1);
			const Spot* pick = nullptr;
			const Spot* best = nullptr;
			const Spot* firstUntried = nullptr;
			int  bestScore = -1;
			bool known = true;
			if (a_force >= 0 && a_force < static_cast<int>(spots.size())) {
				pick = &spots[static_cast<std::size_t>(a_force)];
			} else {
				for (std::size_t i = 0; i < spots.size() && i < g_seatScores.size(); ++i) {
					const auto& spot = spots[i];
					if (!spot.ok || (a_tried & (1u << i))) continue;
					if (!firstUntried) firstUntried = &spot;
					const auto inside = ClearLine(a_head, spot.at, false);   // the camera isn't inside a wall
					const auto sight = inside && *inside ? ClearLine(spot.at, spot.look, true) : inside;
					if (!sight) {
						known = false;
						break;
					}
					if (!*sight) continue;
					const int faces = Framing::FacesClearFrom(spot.at, npcs);
					if (faces > bestScore) {
						bestScore = faces;
						best = &spot;
					}
					if (faces >= static_cast<int>(npcs.size())) {
						pick = &spot;
						break;
					}
				}
				if (!firstUntried) return true;   // every spot tried: the shot stays
			}
			const auto& use = pick ? *pick : best ? *best : *firstUntried;
			const int   used = static_cast<int>(&use - spots.data());
			if (!EnterFreeCamera(a_cam)) return false;
			PlaceFree(a_cam, use.at, use.look);
			// once more a frame later: a camera state that was just entered may set itself up on its first update
			After(50, [at = use.at, look = use.look, seq = g_wseq]() {
				if (g_wseq != seq || g_wmode != WMode::Shoulder) return;
				if (const auto cam = RE::PlayerCamera::GetSingleton()) PlaceFree(cam, at, look);
			});
			if (!a_verify) return true;
			// a forecast from the lines; what the screen shows is checked once the shot is placed (SeatVerify)
			if (a_force >= 0) logger::info("camera: seat: the NPCs from {} again", use.name);
			else if (!known) logger::info("camera: seat: the NPCs from {} ({:.0f} units away; no line-of-sight check here)", use.name, use.at.GetDistance(use.look));
			else if (pick) logger::info("camera: seat: the NPCs from {} ({:.0f} units away, a clear line and every face clear from there)", use.name, use.at.GetDistance(use.look));
			else logger::warn("camera: seat: no spot shows every face clear; {} it is ({} of {} faces, {:.0f} units away)", use.name, std::max(bestScore, 0), npcs.size(),
				use.at.GetDistance(use.look));
			After(kSeatVerifyMs, [seq = g_wseq, tried = a_tried | (1u << used), used]() { SeatVerify(seq, tried, used); });
			return true;
		}

		int SeatCount(std::uint32_t a_bits)
		{
			int n = 0;
			for (; a_bits; a_bits &= a_bits - 1) ++n;
			return n;
		}

		// the seat's main shot on screen: still the free camera (another mod's toggle may have turned it off), and the
		// NPCs' faces shown (Framing::OnScreen); bad, the next spot; after kSeatSpots bad ones, the one that showed the most
		void SeatVerify(std::uint64_t a_seq, std::uint32_t a_tried, int a_used)
		{
			if (g_wseq != a_seq || g_wmode != WMode::Shoulder || !g_seated) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam) return;
			if (!cam->IsInFreeCameraMode()) {
				if (g_seatReentries >= 2) {
					logger::warn("camera: seat: the free camera was turned off again ({} now); left as it is", StateName(cam));
					return;
				}
				++g_seatReentries;
				logger::warn("camera: seat: the free camera went off after the shot was placed ({} now: another toggle, e.g. OStim's free camera); on again", StateName(cam));
				SeatShot(false, a_tried & ~(1u << a_used), a_used, true);
				return;
			}
			Framing::OnScreen(Scene::Actors(), [a_seq, a_tried, a_used](bool a_good, std::string said, int a_score) {
				if (g_wseq != a_seq || g_wmode != WMode::Shoulder || !g_seated) return;
				if (a_good) {
					logger::info("camera: seat: the shot on screen: {}", said);
					return;
				}
				if (a_used >= 0 && a_used < static_cast<int>(g_seatScores.size())) g_seatScores[static_cast<std::size_t>(a_used)] = a_score;
				if (SeatCount(a_tried) < kSeatSpots) {
					logger::info("camera: seat: the shot on screen: {} (score {}); the next spot", said, a_score);
					SeatShot(false, a_tried);
					return;
				}
				int best = -1;
				for (std::size_t i = 0; i < g_seatScores.size(); ++i)
					if (g_seatScores[i] >= 0 && (best < 0 || g_seatScores[i] > g_seatScores[static_cast<std::size_t>(best)])) best = static_cast<int>(i);
				logger::warn("camera: seat: the shot on screen: {}; no more spots tried ({} looked at)", said, SeatCount(a_tried));
				if (best < 0 || best == a_used) {
					if (best >= 0) logger::info("camera: seat: the shot stays: of the spots looked at it shows the most (score {})", a_score);
					return;
				}
				logger::info("camera: seat: back to spot {} of the ones looked at: it showed the most (score {}; this one {})", best + 1,
					g_seatScores[static_cast<std::size_t>(best)], a_score);
				SeatShot(false, a_tried, best, false);
			});
		}

		// main: the NPCs, from beside or above the seated player (MainShotFree; a third-person orbit over the shoulder
		// where the free camera can't be used). front: the player from in front. Set once on each switch.
		void SeatShot(bool a_front, std::uint32_t a_tried, int a_force, bool a_verify)
		{
			if (REL::Module::IsVR()) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!cam || !pc) return;
			// OStim's own free camera is about to come on: placed after it (and the view saved after it, so the end leaves
			// OStim's free camera to OStim, which turns it off when the seat's thread ends)
			if (!cam->IsInFreeCameraMode() && std::chrono::steady_clock::now() < g_seatFreeWait) {
				After(100, [seq = g_wseq, a_front, a_tried, a_force, a_verify]() {
					if (g_wseq == seq && g_seated) SeatShot(a_front, a_tried, a_force, a_verify);
				});
				return;
			}
			if (g_seatFreeWait != std::chrono::steady_clock::time_point{}) {
				logger::info("camera: seat: OStim's free camera is {} (OStimUseFreeCam on)", cam->IsInFreeCameraMode() ? "on; the shot is placed in it" : "not on in time; ours instead");
				g_seatFreeWait = {};
			}
			if (!g_seatViewSaved) {
				SaveWatchView(cam);
				g_seatViewSaved = true;
			}
			const auto head = Bone(pc, "NPC Head [Head]", 0.85f);
			RE::NiPoint3 cast{};
			float count = 0.0f;
			// aimed between each NPC's chest and head (the chest alone tipped the shot down onto a lying pair)
			for (const auto actor : Scene::Actors()) {
				cast += (Bone(actor, "NPC Spine2 [Spn2]", 0.5f) + Bone(actor, "NPC Head [Head]", 0.85f)) * 0.5f;
				count += 1.0f;
			}
			if (count > 0.0f) cast /= count;
			const float facing = pc->GetAngleZ();
			const RE::NiPoint3 ahead{ std::sin(facing), std::cos(facing), 0.0f };
			const auto toCast = cast - head;
			const float planar = std::hypot(toCast.x, toCast.y);
			const bool aimable = !a_front && count > 0.0f && planar >= 1.0f;
			if (!a_front && !aimable) logger::warn("camera: seat: no NPC to aim at; the shot looks ahead of the player");
			const RE::NiPoint3 dir = aimable ? RE::NiPoint3{ toCast.x / planar, toCast.y / planar, 0.0f } : ahead;
			if (aimable) {
				g_wmode = WMode::Shoulder;
				if (MainShotFree(cam, head, cast, dir, planar, a_tried, a_force, a_verify)) return;
				logger::warn("camera: seat: the free camera could not be used; over the shoulder in third person");
			}
			if (cam->IsInFreeCameraMode()) {
				const auto free = static_cast<RE::FreeCameraState*>(cam->currentState.get());
				const RE::NiPoint3 right{ dir.y, -dir.x, 0.0f };
				const auto at = a_front ? head + ahead * 110.0f + RE::NiPoint3{ 0.0f, 0.0f, -10.0f }
				                        : head - dir * 80.0f + right * 25.0f + RE::NiPoint3{ 0.0f, 0.0f, 20.0f };
				const auto look = (a_front ? head : (aimable ? cast : head + ahead * 300.0f)) - at;
				free->translation = at;
				free->rotation.x = std::atan2(-look.z, std::hypot(look.x, look.y));
				free->rotation.y = std::atan2(look.x, look.y);
			} else {
				if (!cam->IsInThirdPerson()) cam->ForceThirdPerson();
				const auto tp = ThirdPersonSlot(cam);
				if (!tp) return;
				const float yaw = a_front ? 3.14159265f : Wrap(std::atan2(dir.x, dir.y) - facing);
				const float pitch = a_front ? 0.1f : std::clamp(std::atan2(-(cast.z - head.z), std::max(planar, 1.0f)) * 0.5f, -0.3f, 0.5f);
				tp->freeRotationEnabled = true;
				tp->freeRotation.x = yaw;
				tp->freeRotation.y = aimable || a_front ? pitch : 0.0f;
				tp->targetZoomOffset = a_front ? 0.1f : 0.35f;
			}
			g_wmode = a_front ? WMode::Front : WMode::Shoulder;
		}

		void SeatViewBack()
		{
			if (!std::exchange(g_seatViewSaved, false)) return;
			RestoreWatchView();
		}
	}

	void SeatClaim(std::function<void(bool)> a_done)
	{
		g_cocOwner = CocOwner::None;
		// the player's zoom before the seat's start changes it (put back when the watch ends, if COC's watch needed another)
		if (!g_zoomSet) {
			g_zoomOrig.reset();
			NoteZoom();
		}
		// Claimed in every WatchCamera mode: without the claim COC's own script films the seat as the player's scene
		// (WatchCamera ostim / off showed the seated player). Only the COC route hands it on (focus main: let go for the
		// watch; focus seat: given to COC as OStim's).
		if (!CocLoaded()) return a_done(true);
		CocThen("ClaimScene", [done = std::move(a_done)](RE::BSScript::Variable a_r) {
			const bool held = a_r.IsBool() && a_r.GetBool();
			if (held) {
				g_cocOwner = CocOwner::Ours;
				logger::info("camera: seat: Cinematic OStim Camera's scene claimed for OStimVN (its own script leaves the seat alone{})",
					CocRoute() ? "" : "; held while seated, WatchCamera is ostim / off");
			} else {
				logger::warn("camera: seat: Cinematic OStim Camera refused the claim ({}); it may film the seat until the seat runs",
					a_r.IsBool() ? "another framework owns the player's scene" : "the call failed");
			}
			done(held);
		}, RE::BSFixedString("OStimVN"));
	}

	void SeatFocus(std::uint32_t a_thread, bool a_seat, const std::string& a_seatScene)
	{
		if (!g_seated || g_wthread != a_thread) {
			// the first shot of this seated watch: the camera of a watch, without starting one
			if (g_wthread != a_thread) WatchEnd("a seated watch");
			g_wthread = a_thread;
			g_wtoggled = false;
			g_wrejoin = false;
			g_watchSetting = GetSettings().watchCamera;
			g_seated = true;
			// the seat's thread just started: with OStim's free camera on, OStim turns it on within 250 ms
			g_seatFreeWait = !REL::Module::IsVR() && OStimGlobal(kOStimFreeCam) != 0.0f ? std::chrono::steady_clock::now() + std::chrono::milliseconds(1200)
			                                                                             : std::chrono::steady_clock::time_point{};
		}
		g_seatReentries = 0;
		const auto seq = ++g_wseq;
		const bool coc = CocRoute();
		std::string via;
		if (!a_seat) {
			if (coc) {
				via = "coc";
				SeatViewBack();
				g_wmode = WMode::None;
				CocZoomReady();   // Improved Camera lets go during the wait below (CocTry checks again before each try)
				// The seat's start reached COC's script before it bound here (a Papyrus round trip later); a second more
				// for a busy VM. Then nobody owns COC's scene, and its watch path can film the NPC thread.
				const int wait = g_cocOwner == CocOwner::Ours ? 1000 : 0;
				After(wait, [seq, a_thread]() {
					if (g_wseq != seq) return;
					CocThen("SceneOwner", [seq, a_thread](RE::BSScript::Variable a_owner) {
						if (g_wseq != seq) return;
						// COC's script took the seat after all (OStim's start event came late): end its filming of the seat
						if (g_cocOwner == CocOwner::None && a_owner.IsString() && std::string_view(a_owner.GetString()) == "OStim") {
							logger::warn("camera: seat: Cinematic OStim Camera films the seat; it is ended so the NPCs can be filmed");
							g_cocOwner = CocOwner::OStim;
						}
						CocRelease([seq, a_thread]() {
							if (g_wseq != seq) return;
							After(800, [seq, a_thread]() { CocTry(seq, a_thread, 0); });
						});
					});
				});
			} else {
				via = "shoulder";
				if (g_cocOwner != CocOwner::Ours && CocLoaded())
					logger::warn("camera: seat: Cinematic OStim Camera's scene is not held by OStimVN ({}); it may film the seat", g_cocOwner == CocOwner::OStim ? "OStim owns it" : "no owner");
				SeatShot(false);
			}
		} else if (coc && !a_seatScene.empty()) {
			via = "coc";
			SeatViewBack();
			g_wmode = WMode::None;
			g_wtoggled = false;   // COC gives its watch up itself when the player's own scene starts
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto handle = pc ? pc->GetHandle() : RE::ActorHandle();
			// what COC's own script does on OStim's start (COC_KeyAlias.StartScene), then one report of the scene
			CocRelease([seq, handle, a_seatScene]() {
				if (g_wseq != seq) return;
				CocThen("ClaimScene", [seq, handle, a_seatScene](RE::BSScript::Variable a_r) {
					if (g_wseq != seq) return;
					if (!(a_r.IsBool() && a_r.GetBool())) {
						logger::warn("camera: seat: Cinematic OStim Camera's scene could not be claimed for OStim; a front shot instead");
						SeatShot(true);
						return;
					}
					g_cocOwner = CocOwner::OStim;
					CocThen("SetSceneSource", nullptr, RE::BSFixedString("OStim"));
					CocThen("SceneStarted", [seq, handle, a_seatScene](RE::BSScript::Variable) {
						if (g_wseq != seq) return;
						const auto actor = handle.get();
						if (!actor) return;
						std::vector<RE::Actor*> actors{ actor.get() };
						CocThen("SceneActors", nullptr, std::move(actors));
						CocThen("SceneAnimation", nullptr, RE::BSFixedString("OStim:" + a_seatScene));
						CocThen("SceneChanged", nullptr, false);
						logger::info("camera: seat: Cinematic OStim Camera films the seat (the player's scene handed to it as OStim's)");
					}, static_cast<RE::Actor*>(nullptr));
				}, RE::BSFixedString("OStim"));
			});
		} else if (coc) {
			// no seat scene to hand to COC (the seat's scene id wasn't read): COC is left filming the NPCs, never stopped
			via = "coc";
			logger::warn("camera: seat: the seat's scene is not known; Cinematic OStim Camera keeps filming the NPCs");
		} else {
			via = "front";
			SeatShot(true);
		}
		logger::info("camera: focus {} via {}", a_seat ? "seat" : "main", via);
	}

	void SeatEnd(bool a_release)
	{
		g_seated = false;
		if (!a_release) {
			g_cocOwner = CocOwner::None;
			return;
		}
		CocRelease(nullptr);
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
			if (!g_zoomSet) g_zoomOrig.reset();
			return;
		}
		++g_wseq;
		g_seated = false;
		g_seatViewSaved = false;
		const auto mode = std::exchange(g_wmode, WMode::None);
		const bool toggled = std::exchange(g_wtoggled, false);
		// a join: the cinematic camera films the player's scene next (AfterJoin), also when it could not film the watch
		// itself (the seat's shoulder shot instead): the U playtest's 07b swap kept the shoulder view of the candles
		g_wrejoin = joining && (mode == WMode::Cinematic || CocRoute());
		if (a_exit == WatchExit::PlayerScene) {
			// OStim has already applied its scene camera by the time ThreadStarted arrives. It takes over any
			// active free-camera input context, and COC stops watching when the player's scene starts.
			if (!g_handedOffSettings.fovBefore) g_handedOffSettings.fovBefore = g_watchChanges.settings.fovBefore;
			if (!g_handedOffSettings.freeSpeedBefore) g_handedOffSettings.freeSpeedBefore = g_watchChanges.settings.freeSpeedBefore;
			g_watchChanges = {};
			CocZoomBack(true);
			logger::info("camera: watch ended ({}); handed off to the player scene", a_why);
			return;
		}
		RestoreWatchView();
		CocZoomBack(joining);   // a join: after the player's scene, as COC films that one
		if (toggled) CocStopIfFilming(g_wseq, thread, 2);
		logger::info("camera: watch ended ({}): {}", a_why, mode == WMode::Cinematic ? "cinematic camera" : mode == WMode::OStim ? "OStim's scene camera put back" :
			mode == WMode::Shoulder || mode == WMode::Front ? "the seat's shot put back" : "no camera of ours was on");
	}

	void RestoreHandedOffSettings()
	{
		const auto settings = std::exchange(g_handedOffSettings, {});
		if (!settings.fovBefore && !settings.freeSpeedBefore && !settings.zoomBefore) return;
		RestoreSettings(settings);
		logger::info("camera: restored pre-watch settings after the player scene");
	}

	void RestoreAfterPlayerScene(std::function<bool()> a_isStillIdle)
	{
		if (!g_handedOffSettings.fovBefore && !g_handedOffSettings.freeSpeedBefore && !g_handedOffSettings.zoomBefore) return;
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
		switch (g_wmode) {
		case WMode::Cinematic: return "cinematic";
		case WMode::OStim: return "ostim";
		case WMode::Shoulder: return "shoulder";
		case WMode::Front: return "front";
		default: return "none";
		}
	}

	void Init()
	{
		Pov::Init();
		Framing::Init();
		static Sink sink;
		if (const auto src = SKSE::GetModCallbackEventSource()) {
			src->AddEventSink(&sink);
			logger::info("camera: watching OStim's furniture changes");
		}
	}

	void Tick(std::uint32_t a_thread)
	{
		Framing::Tick();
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

	// ---------------------------------------------------------------- a new shot when the pose changes
	//
	// Cinematic OStim Camera keeps its shot when the scene changes group (standing to lying, say) until its Shortest
	// Shot has run (iMinShot, 6 s by default; with the shot clock up to 12 s): meanwhile the old standing shot frames the
	// ceiling above the bodies. When OStim VN's scene moves to another pose class (PoseClass.h), a moment later
	// (CameraReframeDelayMs: COC's key script reports the new scene kind first) it asks COC for a new shot of the new
	// group through CinematicOStimCamera.CutNow, a native COC doesn't have yet (notes: the upstream patch). Without it,
	// or without COC, nothing happens; COC re-frames on its own clock as before.
	namespace
	{
		std::atomic<int>           g_pose{ 0 };           // PoseClass::Pose of the scene now (0 = not known yet)
		std::atomic<std::uint64_t> g_reframeSeq{ 0 };
		int                        g_cutNow = -1;         // COC has CutNow: -1 not checked yet, 0 no, 1 yes (game thread)

		bool CocHasCutNow()
		{
			if (g_cutNow >= 0) return g_cutNow == 1;
			g_cutNow = 0;
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
			if (vm && vm->GetScriptObjectType1(RE::BSFixedString("CinematicOStimCamera"), info) && info) {
				const auto funcs = info->GetGlobalFuncIter();
				for (std::uint32_t i = 0; funcs && i < info->GetNumGlobalFuncs(); ++i)
					if (funcs[i].func && funcs[i].func->GetName() == "CutNow") g_cutNow = 1;
			}
			logger::info("camera: re-frame: Cinematic OStim Camera {}", g_cutNow == 1 ? "has CutNow" :
				"has no CutNow (an older build): it re-frames a pose change on its own clock");
			return g_cutNow == 1;
		}
	}

	bool CutNow(std::string a_from)
	{
		if (!CocLoaded() || !CocHasCutNow()) return false;
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new IntCallback([a_from](bool a_ok, int a_v) {
			if (!a_ok || !a_v) logger::info("camera: {}: Cinematic OStim Camera took no new shot (not filming, or Hold This Shot)", a_from);
		}) };
		const auto args = RE::MakeFunctionArguments(RE::BSFixedString("OStim VN"));
		if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", "CutNow", args, cb)) logger::warn("camera: {}: CinematicOStimCamera.CutNow could not be called", a_from);
		return true;
	}

	void PoseChanged(std::uint32_t a_thread, const std::string& a_sceneId)
	{
		if (a_sceneId.empty() || Scenes::IsTransition(a_sceneId)) return;   // a transition plays between the poses
		const auto pose = Scenes::PoseOf(a_sceneId);
		if (pose == PoseClass::Pose::Unknown) return;
		const auto was = static_cast<PoseClass::Pose>(g_pose.exchange(static_cast<int>(pose)));
		if (was == PoseClass::Pose::Unknown || was == pose) return;
		const auto& s = GetSettings();
		if (!s.cameraReframe || !CocLoaded() || !CocHasCutNow()) return;
		const auto seq = ++g_reframeSeq;
		logger::info("camera: re-frame: thread {} moved from {} to {} ({}); a new shot in {} ms", a_thread, PoseClass::Name(was),
			PoseClass::Name(pose), a_sceneId, s.cameraReframeMs);
		After(static_cast<int>(s.cameraReframeMs), [seq, a_thread]() {
			if (g_reframeSeq.load() != seq) return;   // the scene ended or moved again: that move's own cut, if any
			CutNow(fmt::format("re-frame: thread {}", a_thread));
		});
	}

	void SceneEnd()
	{
		Framing::SceneEnd();
		EndPlacement::Cancel();
		Pov::SceneEnd();
		g_pose = 0;
		++g_reframeSeq;
		++g_playerSceneSeq;
		g_running = false;
		++g_holdSeq;
		g_holding = false;
		g_last = g_kept = {};
	}

	// ---- Cinematic OStim Camera across a migration of the player's thread (Camera.h, HoldSceneEnd)
	namespace
	{
		bool          g_endHeld = false;   // COC_KeyAlias is unregistered from OStim's end events (game thread)
		std::uint64_t g_endHoldSeq = 0;

		constexpr const char*                kCocKeyScript = "COC_KeyAlias";
		constexpr const char*                kCocEndHandler = "OnOStimEnd";
		constexpr std::array<const char*, 2> kCocEndEvents{ "ostim_end", "ostim_totalend" };

		// COC's key script: COC_KeyQuest (Cinematic OStim Camera.esp 0x802), alias 0, bound as COC_KeyAlias, which has the
		// handler its end events call. Null, with the reason, for any other layout: then nothing is held.
		RE::BSTSmartPointer<RE::BSScript::Object> CocKeyAlias(std::string& a_why)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			const auto data = RE::TESDataHandler::GetSingleton();
			const auto quest = data ? data->LookupForm<RE::TESQuest>(0x802, "Cinematic OStim Camera.esp") : nullptr;
			if (!vm || !quest) {
				a_why = "COC_KeyQuest not found";
				return {};
			}
			RE::BGSBaseAlias* alias = nullptr;
			for (const auto a : quest->aliases)
				if (a && a->aliasID == 0) alias = a;
			const auto policy = vm->GetObjectHandlePolicy();
			const auto handle = alias && policy ? policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, alias) : 0;
			RE::BSTSmartPointer<RE::BSScript::Object> obj;
			if (!handle || handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, kCocKeyScript, obj) || !obj) {
				a_why = "COC_KeyAlias is not bound on COC_KeyQuest's alias 0";
				return {};
			}
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
			bool handler = false;
			if (vm->GetScriptObjectType1(kCocKeyScript, type) && type) {
				const auto funcs = type->GetMemberFuncIter();
				for (std::uint32_t i = 0; funcs && i < type->GetNumMemberFuncs(); ++i)
					if (funcs[i].func && _stricmp(funcs[i].func->GetName().c_str(), kCocEndHandler) == 0) handler = true;
			}
			if (!handler) {
				a_why = "COC_KeyAlias has no OnOStimEnd";
				return {};
			}
			return obj;
		}

		// one SKSE registration call on COC's key alias (UnregisterForModEvent / RegisterForModEvent); a_then on the game
		// thread once it ran, false when it couldn't be called
		template <class... Args>
		void CocKeyCall(RE::BSTSmartPointer<RE::BSScript::Object> a_obj, const char* a_fn, std::function<void(bool)> a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new DoneCallback(
				[then = a_then](RE::BSScript::Variable) { if (then) then(true); }) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);
			if (!vm || !a_obj || !vm->DispatchMethodCall(a_obj, a_fn, args, cb)) {
				logger::warn("camera: migration: {}.{} could not be called", kCocKeyScript, a_fn);
				if (a_then) a_then(false);
			}
		}
	}

	void HoldSceneEnd(std::function<void(bool)> a_then)
	{
		if (!CocLoaded()) return a_then(false);
		std::string why;
		auto obj = CocKeyAlias(why);
		if (!obj) {
			logger::info("camera: migration: Cinematic OStim Camera will hear the restart ({}); it may hand the view back for a moment", why);
			return a_then(false);
		}
		g_endHeld = true;   // from the first call on: ReleaseSceneEnd registers both again whatever ran
		const auto seq = ++g_endHoldSeq;
		// once: when both ran, or after a second for a busy VM (the migration's own fade gives the calls another 0.5 s)
		auto fired = std::make_shared<bool>(false);
		auto go = [seq, fired, then = std::move(a_then)](bool a_held, const char* a_how) {
			if (std::exchange(*fired, true)) return;
			if (seq != g_endHoldSeq || !g_endHeld) a_held = false;
			logger::info("camera: migration: Cinematic OStim Camera's end events {} ({})", a_held ? "held" : "not held", a_how);
			then(a_held);
		};
		After(1000, [go]() { go(true, "the calls are late"); });
		CocKeyCall(obj, "UnregisterForModEvent", [obj, go](bool a_ok) {
			if (!a_ok) return go(false, "the first call failed");
			CocKeyCall(obj, "UnregisterForModEvent", [go](bool a_ok2) { go(a_ok2, a_ok2 ? "both unregistered" : "the second call failed"); },
				RE::BSFixedString(kCocEndEvents[1]));
		}, RE::BSFixedString(kCocEndEvents[0]));
	}

	void ReleaseSceneEnd(bool a_sceneGone, bool a_loading)
	{
		if (!std::exchange(g_endHeld, false)) return;
		++g_endHoldSeq;
		if (a_loading) return;   // COC_KeyAlias.OnPlayerLoadGame registers its events again
		std::string why;
		if (auto obj = CocKeyAlias(why)) {
			for (const auto ev : kCocEndEvents)
				CocKeyCall(obj, "RegisterForModEvent", nullptr, RE::BSFixedString(ev), RE::BSFixedString(kCocEndHandler));
		} else {
			logger::warn("camera: migration: Cinematic OStim Camera's end events could not be registered again ({})", why);
		}
		if (a_sceneGone) CocThen("SceneEndedBy", nullptr, RE::BSFixedString("OStim"));   // the end its script didn't hear
		logger::info("camera: migration: Cinematic OStim Camera hears scene ends again{}", a_sceneGone ? "; the scene ended meanwhile, so it was told" : "");
	}
}
