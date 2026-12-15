// OSV::Pov: the page's camera selector (a first-person view from any actor in the scene) and the head hiding for
// Improved Camera's first person. See Pov.h.
//
// Head hiding: the actor's face node (hair, eyes, teeth, brows: the head parts) and the third-person armor of the head
// slots (30 head, 31 hair, 41 long hair, 42 circlet, 43 ears; never an item that also fills the body slot) get the
// app-culled flag. Only objects that were visible are flagged and remembered; the restore clears exactly those. The
// flags are applied again after every camera update (an equip or another mod may rebuild or reset them).
//
// POV: the free camera (FreeCameraState) is placed at the actor's eyes after each of its updates. Up is the neck-to-head
// direction; forward is taken from the eye bone (NPCEyeBone) when the skeleton has one, else from the actor's heading,
// and is then kept in the head bone's own frame, so it turns with the head. With PovFocus on, the view instead follows
// a focus point on the nearest partner (PovAim.h), smoothed every frame, clamped to a cone around that head facing;
// the mouse's turns of the free camera become an offset that eases back. Creatures: the race's head bone ("NPC Head
// [Head]", else a node named like a head), the view a little in front of it; a skeleton without one is not offered.
// Cinematic OStim Camera: when it films the scene, its scene is let go (SceneEndedBy) and held for OStimVN while a POV
// runs, then handed back as OStim's (as COC's own script starts one). Improved Camera needs nothing: the free camera is
// not its first person, and it takes over again when the free camera ends.
#include "Pov.h"
#include "PovHead.h"
#include "PovAim.h"
#include "Scenes.h"
#include "Common.h"
#include "Settings.h"
#include "View.h"
#include "Scene.h"
#include "Text.h"

namespace OSV::Pov
{
	namespace
	{
		using Var = RE::BSScript::Variable;
		constexpr auto kFreeContext = RE::ControlMap::InputContextID::kTFCMode;

		bool IsVr() { return REL::Module::IsVR(); }
		bool IcLoaded() { return GetModuleHandleW(L"ImprovedCameraSE.dll") != nullptr || GetModuleHandleW(L"ImprovedCamera.dll") != nullptr; }
		bool CocLoaded() { return GetModuleHandleW(L"CinematicOStimCamera.dll") != nullptr; }

		// ---------------------------------------------------------------- hiding a head
		struct Hidden
		{
			RE::ActorHandle actor;
			std::vector<RE::NiPointer<RE::NiAVObject>> objects;   // the ones flagged here (visible before)
		};
		std::optional<Hidden> g_hidPlayer;   // Improved Camera's first person
		std::optional<Hidden> g_hidPov;      // the POV actor

		std::vector<RE::NiAVObject*> HeadObjects(RE::Actor* a_actor)
		{
			std::vector<RE::NiAVObject*> out;
			if (!a_actor || !a_actor->Is3DLoaded()) return out;
			if (const auto face = a_actor->GetFaceNodeSkinned()) out.push_back(face);
			const auto& biped = a_actor->GetBiped(false);
			if (!biped) return out;
			using Slot = RE::BIPED_OBJECTS;
			const auto body = biped->objects[Slot::kBody].item;
			for (const auto slot : { Slot::kHead, Slot::kHair, Slot::kLongHair, Slot::kCirclet, Slot::kEars }) {
				const auto& o = biped->objects[slot];
				if (!o.partClone || (body && o.item == body)) continue;   // a robe with a hood in the body slot stays
				out.push_back(o.partClone.get());
			}
			return out;
		}

		void HideHead(std::optional<Hidden>& a_slot, RE::Actor* a_actor)
		{
			if (!a_actor) return;
			if (!a_slot || a_slot->actor.get().get() != a_actor) {
				if (a_slot) {
					for (auto& o : a_slot->objects) o->SetAppCulled(false);
				}
				a_slot = Hidden{ a_actor->GetHandle(), {} };
			}
			for (const auto obj : HeadObjects(a_actor)) {
				const bool ours = std::ranges::any_of(a_slot->objects, [obj](const auto& o) { return o.get() == obj; });
				if (ours) {
					if (!obj->GetAppCulled()) obj->SetAppCulled(true);   // something showed it again
				} else if (!obj->GetAppCulled()) {
					obj->SetAppCulled(true);
					a_slot->objects.emplace_back(obj);
				}
			}
		}

		void ShowHead(std::optional<Hidden>& a_slot)
		{
			if (!a_slot) return;
			for (auto& o : a_slot->objects) o->SetAppCulled(false);
			a_slot.reset();
		}

		// ---------------------------------------------------------------- head bones
		RE::NiAVObject* FindHeadNode(RE::NiAVObject* a_root)
		{
			if (!a_root) return nullptr;
			if (const auto n = a_root->GetObjectByName("NPC Head [Head]")) return n;
			RE::NiAVObject* best = nullptr;
			int bestScore = 0;
			RE::BSVisit::TraverseScenegraphObjects(a_root, [&](RE::NiAVObject* a_obj) {
				if (!a_obj->AsNode() || a_obj->name.empty()) return RE::BSVisit::BSVisitControl::kContinue;
				std::string name = a_obj->name.c_str();
				std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				int score = 0;
				if (name.find("[head]") != std::string::npos) score = 3;
				else if (name.ends_with(" head") || name.ends_with("_head") || name == "head") score = 2;
				else if (name.find("head") != std::string::npos && name.find("headtrack") == std::string::npos &&
						 name.find("magic") == std::string::npos && name.find("headpart") == std::string::npos) score = 1;
				if (score > bestScore) {
					best = a_obj;
					bestScore = score;
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			return best;
		}

		RE::NiAVObject* FindEyeNode(RE::NiAVObject* a_root)
		{
			if (!a_root) return nullptr;
			for (const char* n : { "NPCEyeBone", "NPC Eye", "Eye" })
				if (const auto node = a_root->GetObjectByName(n)) return node;
			return nullptr;
		}

		// the contact area: the genital bone (SOS / XPMSSE) when the skeleton has one, else the pelvis
		RE::NiAVObject* FindContactNode(RE::NiAVObject* a_root)
		{
			if (!a_root) return nullptr;
			for (const char* n : { "NPC Genitals01 [Gen01]", "VaginaB1", "Clitoral1", "NPC Pelvis [Pelv]", "NPC Pelvis", "Pelvis" })
				if (const auto node = a_root->GetObjectByName(n)) return node;
			return nullptr;
		}

		RE::NiPoint3 Norm(const RE::NiPoint3& a_v)
		{
			const auto l = a_v.Length();
			return l > 0.0001f ? a_v / l : RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
		}

		aim::V3 V(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }
		RE::NiPoint3 P(const aim::V3& a_v) { return { a_v.x, a_v.y, a_v.z }; }

		long long NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		// an actor's bones for the focus, found again when its 3D changes
		struct Bones
		{
			RE::NiAVObject*               root = nullptr;
			RE::NiPointer<RE::NiAVObject> head, contact;

			bool Get(RE::Actor* a_actor, RE::NiPoint3& a_head, RE::NiPoint3& a_contact)
			{
				if (!a_actor || !a_actor->Is3DLoaded()) return false;
				const auto r = a_actor->Get3D(false);
				if (!r) return false;
				if (r != root) {
					root = r;
					head.reset(FindHeadNode(r));
					contact.reset(FindContactNode(r));
				}
				if (!head) return false;
				a_head = head->world.translate;
				// no pelvis bone (some creatures): halfway between the feet and the head
				a_contact = contact ? contact->world.translate : (r->world.translate + a_head) * 0.5f;
				return true;
			}
		};

		// ---------------------------------------------------------------- the POV
		struct PovState
		{
			RE::ActorHandle actor;
			std::string     id;               // its form id, 8 hex digits
			bool            creature = false;
			bool            enteredFree = false;
			bool            pushedContext = false;
			std::optional<std::pair<RE::NiPoint3, RE::BSTPoint2<float>>> freeBefore;   // the free camera was already on (OStim's): where it was
			bool            haveLocal = false;
			RE::NiAVObject* root = nullptr;    // the 3D the nodes below were found in (found again when it changes)
			RE::NiPointer<RE::NiAVObject> head, eye;
			RE::NiPoint3    localForward;      // in the head bone's frame
			RE::NiPoint3    localUp;
			RE::NiPoint3    smoothForward;
			bool            smoothed = false;
			// the focus (PovAim.h): the partner looked at, the scene's pose, and the smoothed point and direction
			RE::ActorHandle partner;
			Bones           ownBones, partnerBones;
			aim::Pose       pose = aim::Pose::Unknown;
			std::string     sceneId;
			bool            tracking = false;   // focus and look below hold a value
			aim::V3         focus, look;
			long long       lastMs = 0;         // the last camera update (for the smoothing's time step)
			// the player's mouse: an offset on top of the tracked direction, easing back after the mouse stops
			float           offPitch = 0.0f, offYaw = 0.0f;
			long long       inputMs = 0;
			std::optional<RE::BSTPoint2<float>> written;   // the rotation written last (a change since is the mouse)
		};
		std::optional<PovState> g_pov;
		std::uint64_t           g_povSeq = 0;
		enum class CocHold { None, Ours };   // COC's scene let go and held for OStimVN while a POV runs
		CocHold                 g_coc = CocHold::None;
		std::atomic<bool>       g_wantPlayerHide{ false };   // set by Tick: the overlay shows over the player's scene

		std::string Name(RE::Actor* a_actor)
		{
			const char* n = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			return n ? n : "";
		}

		std::string IdOf(RE::Actor* a_actor) { return fmt::format("{:08X}", a_actor->GetFormID()); }

		class DoneCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit DoneCallback(std::function<void(Var)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(Var a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([then = _then, r = std::move(a_result)]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(Var)> _then;
		};

		template <class... Args>
		void Coc(const char* a_fn, std::function<void(Var)> a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!a_then) a_then = [](Var) {};
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new DoneCallback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);
			if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", a_fn, args, cb)) {
				logger::warn("camera: pov: CinematicOStimCamera.{} could not be called", a_fn);
				cb->operator()(Var{});
			}
		}

		// COC stops filming the player's scene (when it films it) and its scene is held for OStimVN; then a_then
		void CocPause(std::function<void()> a_then)
		{
			if (!CocLoaded() || g_coc == CocHold::Ours) return a_then();
			Coc("SceneOwner", [then = std::move(a_then)](Var a_owner) {
				const std::string owner = a_owner.IsString() ? std::string(a_owner.GetString()) : std::string();
				const auto claim = [then]() {
					Coc("ClaimScene", [then](Var a_r) {
						if (a_r.IsBool() && a_r.GetBool()) {
							g_coc = CocHold::Ours;
							logger::info("camera: pov: Cinematic OStim Camera paused (its scene held for OStimVN)");
						}
						then();
					}, RE::BSFixedString("OStimVN"));
				};
				if (owner.empty() || owner == "OStimVN") return claim();
				logger::info("camera: pov: Cinematic OStim Camera filmed the scene for {}; it lets go", owner);
				Coc("SceneEndedBy", [claim](Var) { claim(); }, RE::BSFixedString(owner));
			});
		}

		// the scene back to COC, as its own script hands it OStim's scene
		void CocResume(const std::vector<RE::Actor*>& a_actors, const std::string& a_sceneId)
		{
			if (g_coc != CocHold::Ours) return;
			g_coc = CocHold::None;
			std::vector<RE::ActorHandle> handles;
			for (const auto a : a_actors) if (a) handles.push_back(a->GetHandle());
			Coc("SceneEndedBy", [handles, a_sceneId](Var) {
				if (handles.empty()) return;
				Coc("ClaimScene", [handles, a_sceneId](Var a_r) {
					if (!(a_r.IsBool() && a_r.GetBool())) {
						logger::warn("camera: pov: Cinematic OStim Camera's scene could not be handed back");
						return;
					}
					Coc("SetSceneSource", nullptr, RE::BSFixedString("OStim"));
					Coc("SceneStarted", [handles, a_sceneId](Var) {
						std::vector<RE::Actor*> actors;
						for (const auto& h : handles) if (const auto a = h.get()) actors.push_back(a.get());
						if (actors.empty()) return;
						Coc("SceneActors", nullptr, std::move(actors));
						if (!a_sceneId.empty()) Coc("SceneAnimation", nullptr, RE::BSFixedString("OStim:" + a_sceneId));
						Coc("SceneChanged", nullptr, false);
						logger::info("camera: pov: Cinematic OStim Camera films the scene again");
					}, static_cast<RE::Actor*>(nullptr));
				}, RE::BSFixedString("OStim"));
			}, RE::BSFixedString("OStimVN"));
		}

		bool EnterFree(PovState& a_pov)
		{
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam) return false;
			if (cam->IsInFreeCameraMode()) {
				const auto free = static_cast<RE::FreeCameraState*>(cam->currentState.get());
				if (!a_pov.enteredFree && !a_pov.freeBefore) a_pov.freeBefore = std::make_pair(free->translation, free->rotation);
			} else {
				cam->ToggleFreeCameraMode(false);
				if (!cam->IsInFreeCameraMode()) return false;
				a_pov.enteredFree = true;
				if (const auto map = RE::ControlMap::GetSingleton()) {
					map->PushInputContext(kFreeContext);
					a_pov.pushedContext = true;
				}
			}
			return true;
		}

		void LeaveFree(const PovState& a_pov)
		{
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (a_pov.enteredFree && cam && cam->IsInFreeCameraMode()) cam->ToggleFreeCameraMode(false);
			else if (a_pov.freeBefore && cam && cam->IsInFreeCameraMode()) {
				const auto free = static_cast<RE::FreeCameraState*>(cam->currentState.get());
				free->translation = a_pov.freeBefore->first;
				free->rotation = a_pov.freeBefore->second;
			}
			if (a_pov.pushedContext) {
				if (const auto map = RE::ControlMap::GetSingleton()) {
					const auto& stack = map->GetRuntimeData().contextPriorityStack;
					if (!stack.empty() && stack.back() == kFreeContext) map->PopInputContext(kFreeContext);
				}
			}
		}

		void EndPov(const char* a_why, const std::vector<RE::Actor*>& a_actors, const std::string& a_sceneId)
		{
			if (!g_pov) return;
			const auto pov = *g_pov;
			g_pov.reset();
			++g_povSeq;
			ShowHead(g_hidPov);
			LeaveFree(pov);
			CocResume(a_actors, a_sceneId);
			logger::info("camera: pov: back to the cinematic view ({})", a_why);
		}

		// where the eyes are and where they look, this frame
		bool EyeFrame(PovState& a_pov, RE::NiPoint3& a_at, RE::NiPoint3& a_forward, RE::NiPoint3& a_up)
		{
			const auto actor = a_pov.actor.get();
			if (!actor || !actor->Is3DLoaded()) return false;
			const auto root = actor->Get3D(false);
			if (!root) return false;
			if (root != a_pov.root) {
				a_pov.root = root;
				a_pov.head.reset(FindHeadNode(root));
				a_pov.eye.reset(a_pov.creature ? nullptr : FindEyeNode(root));
			}
			const auto head = a_pov.head.get();
			if (!head) return false;
			const auto& R = head->world.rotate;
			const auto headPos = head->world.translate;
			const auto eye = a_pov.eye.get();
			if (!a_pov.haveLocal) {
				RE::NiPoint3 up{ 0.0f, 0.0f, 1.0f };
				if (head->parent) up = Norm(headPos - head->parent->world.translate);
				const auto az = actor->GetAngleZ();
				RE::NiPoint3 fwd{ std::sin(az), std::cos(az), 0.0f };
				if (eye) {
					auto f = eye->world.translate - headPos;
					f = f - up * f.Dot(up);
					if (f.Length() > 0.5f) fwd = f;
				}
				fwd = Norm(fwd - up * fwd.Dot(up));
				// into the head bone's frame (R is a rotation: its transpose is its inverse)
				const auto Rt = R.Transpose();
				a_pov.localForward = Norm(Rt * fwd);
				a_pov.localUp = Norm(Rt * up);
				a_pov.haveLocal = true;
			}
			const auto fwd = Norm(R * a_pov.localForward);
			const auto up = Norm(R * a_pov.localUp);
			const float scale = std::max(0.3f, actor->GetScale());
			if (eye) a_at = eye->world.translate + fwd * (3.0f * scale);
			else a_at = headPos + up * (a_pov.creature ? 4.0f * scale : 6.0f * scale) + fwd * (a_pov.creature ? 18.0f * scale : 10.0f * scale);
			// a little smoothing against the animation's jitter
			if (!a_pov.smoothed) {
				a_pov.smoothForward = fwd;
				a_pov.smoothed = true;
			} else {
				a_pov.smoothForward = Norm(a_pov.smoothForward * 0.7f + fwd * 0.3f);
			}
			a_forward = a_pov.smoothForward;
			a_up = up;
			return true;
		}

		// the nearest other actor of the scene (by the contact bones; the partner the POV looks at)
		RE::Actor* NearestPartner(RE::Actor* a_pov, const std::vector<RE::Actor*>& a_actors)
		{
			if (!a_pov) return nullptr;
			const auto at = [](RE::Actor* a) {
				const auto r = a->Is3DLoaded() ? a->Get3D(false) : nullptr;
				const auto c = r ? FindContactNode(r) : nullptr;
				return c ? c->world.translate : a->GetPosition();
			};
			const auto from = at(a_pov);
			RE::Actor* best = nullptr;
			float      bestD = 0.0f;
			for (const auto a : a_actors) {
				if (!a || a == a_pov || !a->Is3DLoaded()) continue;
				const float d = at(a).GetDistance(from);
				if (!best || d < bestD) {
					best = a;
					bestD = d;
				}
			}
			return best;
		}

		aim::Pose AimPose(const std::string& a_sceneId)
		{
			switch (Scenes::PoseOf(a_sceneId)) {
			case PoseClass::Pose::Standing: return aim::Pose::Standing;
			case PoseClass::Pose::Low: return aim::Pose::Low;
			case PoseClass::Pose::Lying: return aim::Pose::Lying;
			default: return aim::Pose::Unknown;
			}
		}

		// what the POV focuses on in this scene: the nearest partner and the pose (a transition keeps the last ones)
		void Refocus(PovState& a_pov, const std::vector<RE::Actor*>& a_actors, const std::string& a_sceneId)
		{
			a_pov.sceneId = a_sceneId;
			if (!a_sceneId.empty() && Scenes::IsTransition(a_sceneId)) return;
			if (const auto p = AimPose(a_sceneId); p != aim::Pose::Unknown || a_pov.pose == aim::Pose::Unknown) a_pov.pose = p;
			const auto actor = a_pov.actor.get();
			const auto partner = NearestPartner(actor.get(), a_actors);
			const auto was = a_pov.partner.get();
			a_pov.partner = partner ? partner->GetHandle() : RE::ActorHandle{};
			if (!GetSettings().povFocus) return;
			if (partner && partner != was.get())
				logger::info("camera: pov: focus on {} ({})", Name(partner), PoseClass::Name(static_cast<PoseClass::Pose>(a_pov.pose)));
			else if (!partner)
				logger::info("camera: pov: no one else in the scene; the view follows the head");
		}

		// the tracked look direction this frame (false: no focus, the head's facing stays)
		bool Track(PovState& a_pov, const RE::NiPoint3& a_eye, const RE::NiPoint3& a_fwd, const RE::NiPoint3& a_up, float a_dt, aim::V3& a_dir)
		{
			const auto& s = GetSettings();
			if (!s.povFocus) return false;
			const auto actor = a_pov.actor.get();
			const auto partner = a_pov.partner.get();
			RE::NiPoint3 ownHead, ownContact, partnerHead, partnerContact;
			if (!partner || !a_pov.ownBones.Get(actor.get(), ownHead, ownContact) ||
				!a_pov.partnerBones.Get(partner.get(), partnerHead, partnerContact)) {
				a_pov.tracking = false;
				return false;
			}
			aim::Scene sc{ V(a_eye), V(a_fwd), V(a_up), V(ownContact), V(partnerHead), V(partnerContact), a_pov.pose };
			const auto target = aim::Focus(sc);
			const float tau = std::max(0.01f, static_cast<float>(s.povFocusSettleMs) / 1000.0f / 3.0f);   // ~95% in the settle time
			if (!a_pov.tracking) {
				a_pov.focus = target;
				a_pov.look = aim::Clamp(target - sc.eye, sc.forward, sc.up);
				a_pov.tracking = true;
			} else {
				a_pov.focus = aim::Lerp(a_pov.focus, target, aim::Follow(a_dt, tau * 0.6f));   // the bones' jitter
				const auto want = aim::Clamp(a_pov.focus - sc.eye, sc.forward, sc.up);
				a_pov.look = aim::Clamp(aim::Lerp(a_pov.look, want, aim::Follow(a_dt, tau)), sc.forward, sc.up);
			}
			a_dir = a_pov.look;
			return true;
		}

		void PlaceCamera(RE::FreeCameraState* a_free)
		{
			if (!g_pov || !a_free) return;
			auto& pov = *g_pov;
			const auto now = NowMs();
			const float dt = pov.lastMs ? std::clamp(static_cast<float>(now - pov.lastMs) / 1000.0f, 0.0f, 0.25f) : 0.0f;
			pov.lastMs = now;
			const bool focusOn = GetSettings().povFocus;
			// the mouse turned the free camera since the last write: that turn becomes the look offset
			if (focusOn && pov.written) {
				const float dp = a_free->rotation.x - pov.written->x;
				const float dy = aim::WrapPi(a_free->rotation.y - pov.written->y);
				if (std::fabs(dp) > 1e-5f || std::fabs(dy) > 1e-5f) {
					pov.offPitch = std::clamp(pov.offPitch + dp, -1.2f, 1.2f);
					pov.offYaw = std::clamp(aim::WrapPi(pov.offYaw + dy), -1.6f, 1.6f);
					pov.inputMs = now;
				}
			}
			RE::NiPoint3 at, fwd, up;
			if (!EyeFrame(pov, at, fwd, up)) return;
			a_free->translation = at;
			aim::V3 dir;
			if (focusOn && Track(pov, at, fwd, up, dt, dir)) {
				// the offset eases back to the focus ~2 s after the mouse stops
				if (now - pov.inputMs > 300) {
					const float k = 1.0f - aim::Follow(dt, 0.6f);
					pov.offPitch *= k;
					pov.offYaw *= k;
				}
				const float pitch = std::atan2(-dir.z, std::hypot(dir.x, dir.y)) + pov.offPitch;
				a_free->rotation.x = std::clamp(pitch, -1.5f, 1.5f);
				a_free->rotation.y = std::atan2(dir.x, dir.y) + pov.offYaw;
			} else {
				a_free->rotation.x = std::atan2(-fwd.z, std::hypot(fwd.x, fwd.y));
				a_free->rotation.y = std::atan2(fwd.x, fwd.y);
			}
			pov.written = a_free->rotation;
			if (const auto actor = pov.actor.get()) HideHead(g_hidPov, actor.get());
		}

		// the player's head: hidden only while the rendered view is the player's own first person (PovHead.h). Asked
		// on every camera update (first, third and free) and every poll, so any other view shows it again at once.
		void PlayerHead()
		{
			using namespace detail;
			HeadView v;
			v.overlay = g_wantPlayerHide.load();
			v.pov = g_pov.has_value();
			v.setting = GetSettings().hideHeadFirstPerson;
			v.ic = IcLoaded();
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (cam && cam->IsInFreeCameraMode()) v.mode = CamMode::Free;
			else if (cam && cam->IsInFirstPerson()) v.mode = CamMode::First;
			else if (cam && cam->IsInThirdPerson() && cam->currentState) {
				v.mode = CamMode::Third;
				v.zoom = static_cast<RE::ThirdPersonState*>(cam->currentState.get())->currentZoomOffset;
				if (const auto min = RE::GetINISetting("fMinCurrentZoom:Camera")) v.minZoom = min->data.f;
			}
			const bool want = HidePlayerHead(v);
			if (want) {
				if (!g_hidPlayer) logger::info("camera: head: the player's head hidden (Improved Camera's first person)");
				HideHead(g_hidPlayer, RE::PlayerCharacter::GetSingleton());
			} else if (g_hidPlayer) {
				ShowHead(g_hidPlayer);
				logger::info("camera: head: the player's head shown again ({})", v.mode == CamMode::Free ? "free camera" :
					v.mode == CamMode::Other ? "another camera" : !v.overlay ? "overlay closed" : v.pov ? "a POV" : "third person");
			}
		}

		struct FreeUpdate
		{
			static void Thunk(RE::FreeCameraState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				PlaceCamera(a_this);   // this frame's root transform comes from these
				original(a_this, a_next);
				PlaceCamera(a_this);
				PlayerHead();   // the free camera is never the player's first person: a hidden head shows
			}
			static inline REL::Relocation<decltype(Thunk)> original;
		};
		struct FirstUpdate
		{
			static void Thunk(RE::FirstPersonState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				original(a_this, a_next);
				PlayerHead();
			}
			static inline REL::Relocation<decltype(Thunk)> original;
		};
		struct ThirdUpdate
		{
			static void Thunk(RE::ThirdPersonState* a_this, RE::BSTSmartPointer<RE::TESCameraState>& a_next)
			{
				original(a_this, a_next);
				PlayerHead();
			}
			static inline REL::Relocation<decltype(Thunk)> original;
		};

		RE::Actor* Find(const std::vector<RE::Actor*>& a_actors, const std::string& a_id)
		{
			for (const auto a : a_actors)
				if (a && Text::Lower(IdOf(a)) == Text::Lower(a_id)) return a;
			return nullptr;
		}

		std::string CurrentSceneId()
		{
			return Scene::CurrentSceneId();
		}
	}

	void Init()
	{
		if (IsVr()) {
			logger::info("camera: pov: off in VR");
			return;
		}
		REL::Relocation<std::uintptr_t> free{ RE::VTABLE_FreeCameraState[0] };
		FreeUpdate::original = free.write_vfunc(0x3, FreeUpdate::Thunk);
		REL::Relocation<std::uintptr_t> first{ RE::VTABLE_FirstPersonState[0] };
		FirstUpdate::original = first.write_vfunc(0x3, FirstUpdate::Thunk);
		REL::Relocation<std::uintptr_t> third{ RE::VTABLE_ThirdPersonState[0] };
		ThirdUpdate::original = third.write_vfunc(0x3, ThirdUpdate::Thunk);
		logger::info("camera: pov: camera hooks in (Improved Camera {}, Cinematic OStim Camera {})", IcLoaded() ? "found" : "not found",
			CocLoaded() ? "found" : "not found");
	}

	json Options(const std::vector<RE::Actor*>& a_actors)
	{
		json list = json::array();
		list.push_back({ { "id", "cinematic" }, { "name", "Cinematic" } });
		if (IsVr()) return list;
		for (const auto a : a_actors) {
			if (!a || !a->Is3DLoaded() || !FindHeadNode(a->Get3D(false))) continue;
			const auto race = a->GetRace();
			const bool creature = race && !race->HasKeywordString("ActorTypeNPC");
			list.push_back({ { "id", IdOf(a) }, { "name", Name(a) }, { "creature", creature }, { "player", a->IsPlayerRef() } });
		}
		return list;
	}

	std::string Current() { return g_pov ? g_pov->id : std::string("cinematic"); }

	bool Set(const std::string& a_view, const std::vector<RE::Actor*>& a_actors, std::string& a_err)
	{
		if (a_view == "cinematic" || a_view.empty()) {
			EndPov("the player's choice", a_actors, CurrentSceneId());
			return true;
		}
		if (IsVr()) {
			a_err = "no first-person views in VR";
			return false;
		}
		const auto actor = Find(a_actors, a_view);
		if (!actor) {
			a_err = "that actor isn't in the scene";
			return false;
		}
		if (!actor->Is3DLoaded() || !FindHeadNode(actor->Get3D(false))) {
			a_err = "no head to look from";
			return false;
		}
		if (g_pov && g_pov->id == IdOf(actor)) {
			// the same view again: look at the focus again (the mouse's offset goes, the partner is chosen again)
			g_pov->offPitch = g_pov->offYaw = 0.0f;
			Refocus(*g_pov, a_actors, CurrentSceneId());
			return true;
		}
		const auto race = actor->GetRace();
		PovState next;
		next.actor = actor->GetHandle();
		next.id = IdOf(actor);
		next.creature = race && !race->HasKeywordString("ActorTypeNPC");
		if (g_pov) {
			// from one actor to another: the free camera stays, the other head comes back
			ShowHead(g_hidPov);
			next.enteredFree = g_pov->enteredFree;
			next.pushedContext = g_pov->pushedContext;
			next.freeBefore = g_pov->freeBefore;
			// the look glides from where it was to the new actor's focus
			next.tracking = g_pov->tracking;
			next.look = g_pov->look;
			next.focus = g_pov->focus;
			Refocus(next, a_actors, CurrentSceneId());
			g_pov = next;
			logger::info("camera: pov: {}'s view{}", Name(actor), next.creature ? " (a creature)" : "");
			return true;
		}
		ShowHead(g_hidPlayer);
		Refocus(next, a_actors, CurrentSceneId());
		g_pov = next;
		const auto seq = ++g_povSeq;
		const auto name = Name(actor);
		CocPause([seq, name]() {
			// the POV ended (or never got the camera) while COC's scene was being claimed: COC gets the scene back, never left
			// paused for the rest of the scene
			if (seq != g_povSeq || !g_pov) {
				if (!g_pov) CocResume(Scene::Actors(), CurrentSceneId());
				return;
			}
			if (!EnterFree(*g_pov)) {
				logger::warn("camera: pov: the free camera could not be entered");
				g_pov.reset();
				++g_povSeq;
				CocResume(Scene::Actors(), CurrentSceneId());
				return;
			}
			logger::info("camera: pov: {}'s view", name);
		});
		return true;
	}

	void Tick(bool a_playerScene)
	{
		g_wantPlayerHide = a_playerScene && View::Shown();
		PlayerHead();   // any camera state, also one without an update hook here
		if (!g_pov) return;
		const auto actor = g_pov->actor.get();
		const auto cam = RE::PlayerCamera::GetSingleton();
		if (!actor || !actor->Is3DLoaded() || !Scene::InAnyThread(actor.get()) || !a_playerScene) {
			EndPov("the actor left the scene", Scene::Actors(), CurrentSceneId());
		} else if (cam && !cam->IsInFreeCameraMode() && (g_pov->enteredFree || g_pov->freeBefore)) {
			// another mod took the camera back: the POV is over, nothing of ours to undo
			g_pov->enteredFree = false;
			g_pov->freeBefore.reset();
			EndPov("another mod took the camera", Scene::Actors(), CurrentSceneId());
		} else if (const auto id = CurrentSceneId(); id != g_pov->sceneId) {
			Refocus(*g_pov, Scene::Actors(), id);   // a new scene: the view glides to its focus
		}
	}


	void SceneEnd()
	{
		g_wantPlayerHide = false;
		if (g_pov) {
			const auto pov = *g_pov;
			g_pov.reset();
			++g_povSeq;
			LeaveFree(pov);
			logger::info("camera: pov: the scene ended; the view is back");
		}
		ShowHead(g_hidPov);
		ShowHead(g_hidPlayer);
		if (g_coc == CocHold::Ours) {
			g_coc = CocHold::None;
			if (CocLoaded()) Coc("SceneEndedBy", nullptr, RE::BSFixedString("OStimVN"));
		}
	}
}
