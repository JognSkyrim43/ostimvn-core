// The story page's framing check: see Framing.h. The verdict's rules are FrameCheck.h (unit-tested).
#include "Framing.h"
#include "FrameCheck.h"
#include "Ray.h"
#include "Camera.h"
#include "Depth.h"
#include "Pov.h"
#include "Scene.h"
#include "View.h"

namespace OSV::Framing
{
	namespace
	{
		using Var = RE::BSScript::Variable;
		constexpr auto kFreeContext = RE::ControlMap::InputContextID::kTFCMode;
		constexpr int  kFirstCheckMs = 900;     // after the page shows: the camera's cut for the new scene has landed
		constexpr int  kSecondCheckMs = 4000;   // once more while the page stays up (a cinematic cut after the first)
		constexpr long long kHandQuietMs = 8000;   // the player turned the camera by hand this recently: left alone
		// Cinematic OStim Camera cuts on its own clock (6-12 s a shot): its later cuts are watched while a page is up
		constexpr int kWatchMs = 2500;
		constexpr int kWatchLast = 50;            // about two minutes on one page
		constexpr int kFirstWatch = 2;            // attempts 0 and 1 are the page's own checks, 2 on the watch
		// the story shot is looked at on screen this long after it is placed (its placement repeats until 600 ms); a bad
		// look moves it to the next spot, at most kShotSpots spots per page
		constexpr int kVerifyMs = 1000;
		constexpr int kShotSpots = 5;   // the Y playtest's 02 F: the first three spots were all behind the bed frame
		// a CutNow's new shot is looked at this long after the ask (COC cuts on its next frame, then settles), and at most
		// kMaxCuts asks a page: then the story shot
		constexpr int kCutRecheckMs = 1100;
		constexpr int kMaxCuts = 2;

		const char* kBones[] = { "NPC Head [Head]", "NPC Spine2 [Spn2]", "NPC Spine1 [Spn1]", "NPC Pelvis [Pelv]", "NPC L UpperArm [LUar]",
			"NPC R UpperArm [RUar]", "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]" };

		long long NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		std::atomic<long long> g_handAt{ 0 };   // the last time the player turned or moved the camera by hand

		class HandSink final : public RE::BSTEventSink<RE::InputEvent*>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				if (!a_events) return RE::BSEventNotifyControl::kContinue;
				const bool cursor = View::CursorOn();   // the mouse moves the page's cursor then, not the camera
				const auto cam = RE::PlayerCamera::GetSingleton();
				const bool free = cam && cam->IsInFreeCameraMode();
				const auto ue = RE::UserEvents::GetSingleton();
				for (auto e = *a_events; e; e = e->next) {
					switch (e->GetEventType()) {
					case RE::INPUT_EVENT_TYPE::kMouseMove:
						if (!cursor) g_handAt = NowMs();
						break;
					case RE::INPUT_EVENT_TYPE::kThumbstick:
						if (const auto t = static_cast<RE::ThumbstickEvent*>(e); t->IsRight() || free) {
							if (t->xValue != 0.0f || t->yValue != 0.0f) g_handAt = NowMs();
						}
						break;
					case RE::INPUT_EVENT_TYPE::kButton:
						if (const auto b = e->AsButtonEvent(); free && ue && b && b->IsPressed()) {
							const auto& name = b->QUserEvent();
							if (name == ue->forward || name == ue->back || name == ue->strafeLeft || name == ue->strafeRight) g_handAt = NowMs();
						}
						break;
					default: break;
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		struct Held
		{
			bool        on = false;
			bool        enteredFree = false;
			bool        pushedContext = false;
			std::string beat;
		};
		Held                          g_held;
		std::uint64_t                 g_seq = 0;       // bumps on each page, release and scene end: late checks are dropped
		std::string                   g_lastPage;      // "<epoch>:<visit>": one check per page
		bool                          g_actedThisPage = false;
		int                           g_badStreak = 0;  // bad watch checks in a row (a cut that lands bad for a moment isn't acted on)
		int                           g_cutAsks = 0;    // CutNow asks on this page
		std::vector<RE::ActorHandle>  g_partners;

		// Cinematic OStim Camera stopped by OStim VN (a build without CutNow): our story shot holds across pages until
		// OStim's scene moves on, then COC films again (Start with the same partner)
		struct Taken
		{
			bool            on = false;
			std::uint64_t   id = 0;
			RE::ActorHandle partner;
		};
		Taken         g_taken;
		std::uint64_t g_takeIds = 0;
		std::string   g_sceneId;       // OStim's scene now (SceneMoved)
		bool          g_joinPage = false;   // the player's scene came from a join or swap: its first page is checked
		std::string   g_pageBeat;           // the page now (the watch that resumes after the story shot hands back)
		std::string   g_pageWhy;            // why the page is checked ("choice", "end", ...)

		// a choice prompt or the end panel stands over the text box: faces must sit higher
		float MinFaceY(const std::string& a_why) { return a_why == "choice" || a_why == "end" ? FrameCheck::kChoiceBox : FrameCheck::kTextBox; }

		void Check(std::uint64_t a_seq, std::string a_beat, std::string a_why, int a_attempt);
		void Verify(std::uint64_t a_seq, std::uint32_t a_tried, const char* a_spot);
		void AskCut(std::uint64_t a_seq, const std::string& a_where);
		void CutRecheck(std::uint64_t a_seq, std::string a_where);

		void After(int a_ms, std::function<void()> a_fn)
		{
			std::thread([a_ms, fn = std::move(a_fn)]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
				SKSE::GetTaskInterface()->AddTask(fn);
			}).detach();
		}

		class Callback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Callback(std::function<void(Var)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(Var a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([then = _then, r = std::move(a_result)]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(Var)> _then;
		};

		bool CocLoaded() { return GetModuleHandleW(L"CinematicOStimCamera.dll") != nullptr; }

		FrameCheck::Vec V(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }

		// the neck, head and upper chest an actor's occluders and face are drawn from (FrameCheck::BodyHides)
		FrameCheck::Body BodyOf(RE::Actor* a_actor)
		{
			const auto head = Ray::Bone(a_actor, "NPC Head [Head]", 0.9f);
			const auto root = a_actor->Get3D();
			const auto neckNode = root ? root->GetObjectByName("NPC Neck [Neck]") : nullptr;
			const auto neck = neckNode ? neckNode->world.translate : head - RE::NiPoint3{ 0.0f, 0.0f, 10.0f };
			FrameCheck::Body body{ V(neck), V(head), V(Ray::Bone(a_actor, "NPC Spine2 [Spn2]", 0.6f)) };
			const auto pelvis = root ? root->GetObjectByName("NPC Pelvis [Pelv]") : nullptr;
			const auto lArm = root ? root->GetObjectByName("NPC L UpperArm [LUar]") : nullptr;
			const auto rArm = root ? root->GetObjectByName("NPC R UpperArm [RUar]") : nullptr;
			if (pelvis && lArm && rArm) {
				body.pelvis = V(pelvis->world.translate);
				body.lArm = V(lArm->world.translate);
				body.rArm = V(rArm->world.translate);
				body.torso = true;
			}
			return body;
		}

		// the water's surface where the actors are (a bath, a lake); not finite when there is none near them
		float WaterAt(const std::vector<RE::Actor*>& a_actors)
		{
			for (const auto a : a_actors) {
				const float w = a->GetWaterHeight();
				// only near the bodies: the sea far under a cliff-top house is no occluder
				if (std::isfinite(w) && w > a->GetPositionZ() - 60.0f && w < a->GetPositionZ() + 250.0f) return w;
			}
			return std::numeric_limits<float>::quiet_NaN();
		}

		// is a_actor's face behind another actor's head or shoulders, seen from a_at? (a_skip: a body that doesn't count,
		// e.g. the player's own in first person). The name of the actor in the way, else nullptr.
		const char* HeadInTheWay(const RE::NiPoint3& a_at, RE::Actor* a_actor, const std::vector<RE::Actor*>& a_actors, const RE::Actor* a_skip)
		{
			const auto face = FrameCheck::Face(BodyOf(a_actor));
			for (const auto other : a_actors) {
				if (other == a_actor || other == a_skip || !other->Get3D()) continue;
				if (FrameCheck::BodyHides(V(a_at), BodyOf(other), face)) {
					const char* n = other->GetDisplayFullName();
					return n && *n ? n : "?";
				}
			}
			return nullptr;
		}

		// CinematicOStimCamera.Start(partner) / Stop(): each only records a request; COC acts on its next frame
		bool CocCall(const char* a_fn, RE::Actor* a_partner)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			if (!vm) return false;
			if (a_partner) {
				auto args = RE::MakeFunctionArguments(std::move(a_partner));
				return vm->DispatchStaticCall("CinematicOStimCamera", a_fn, args, none);
			}
			auto args = RE::MakeFunctionArguments();
			return vm->DispatchStaticCall("CinematicOStimCamera", a_fn, args, none);
		}
		bool IcLoaded() { return GetModuleHandleW(L"ImprovedCameraSE.dll") != nullptr || GetModuleHandleW(L"ImprovedCamera.dll") != nullptr; }

		// is Cinematic OStim Camera filming now? a_then(false) without it
		void CocFilming(std::function<void(bool)> a_then)
		{
			if (!CocLoaded()) return a_then(false);
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback([then = a_then](Var r) {
				then(r.IsBool() ? r.GetBool() : r.IsInt() ? r.GetSInt() != 0 : false);
			}) };
			const auto args = RE::MakeFunctionArguments();
			if (!vm || !vm->DispatchStaticCall("CinematicOStimCamera", "IsActive", args, cb)) a_then(false);
		}

		// the player's own eyes: the first-person state, or Improved Camera's first person (third person zoomed in under its limit)
		bool FirstPerson(RE::PlayerCamera* a_cam)
		{
			if (a_cam->IsInFirstPerson()) return true;
			if (!IcLoaded() || !a_cam->IsInThirdPerson()) return false;
			const auto tp = static_cast<RE::ThirdPersonState*>(a_cam->currentState.get());
			const auto min = RE::GetINISetting("fMinCurrentZoom:Camera");
			return tp->currentZoomOffset < (min ? min->data.f : -0.2f) + 0.03f;
		}

		const char* StateName(RE::PlayerCamera* a_cam)
		{
			if (!a_cam || !a_cam->currentState) return "none";
			switch (a_cam->currentState->id) {
			case RE::CameraState::kFirstPerson: return "first person";
			case RE::CameraState::kFree: return "free camera";
			case RE::CameraState::kThirdPerson: return "third person";
			case RE::CameraState::kFurniture: return "furniture";
			case RE::CameraState::kAnimated: return "animated";
			default: return "other";
			}
		}

		// What the rendered camera shows, from the lines and the projection now (Look); the depth buffer's reads at each face
		// and chest (Depth.h) come back a frame or two later and are folded in (Fold) before the verdict.
		struct Seen
		{
			std::vector<FrameCheck::ActorSight> sights;
			std::vector<std::string>            names;
			std::vector<int>                    head, chest;   // per sight: its first of FrameCheck::kProbes probes, or -1
			std::vector<Depth::Probe>           probes;
			std::vector<std::size_t>            anchors;
			std::optional<FrameCheck::DepthFit> fit;
			bool                                walled = false;
			std::string                         detail;
		};

		// a_minY: the lowest a face may sit on screen (FrameCheck::kChoiceBox with a choice prompt up). a_depth: probes for
		// the depth buffer are made (not in the player's own first-person view: their arms are in front of everyone)
		Seen Look(const std::vector<RE::Actor*>& a_actors, bool a_firstPerson, float a_minY, bool a_depth)
		{
			Seen out;
			const auto camera = RE::Main::WorldRootCamera();
			if (!camera) return out;
			const auto at = camera->world.translate;
			const RE::NiRect<float> port{ 0.0f, 1.0f, 1.0f, 0.0f };
			const auto& m = camera->GetRuntimeData().worldToCam;
			// a Gamebryo camera looks along its local x; its up is local y, its right local z
			const auto& r = camera->world.rotate;
			const RE::NiPoint3 fwd{ r.entry[0][0], r.entry[1][0], r.entry[2][0] }, up{ r.entry[0][1], r.entry[1][1], r.entry[2][1] },
				right{ r.entry[0][2], r.entry[1][2], r.entry[2][2] };
			const auto project = [&](const RE::NiPoint3& p, float& x, float& y, float& z) { RE::NiCamera::WorldPtToScreenPt3(m, port, p, x, y, z, 1e-5f); };
			if (a_depth) {
				float x = 0, y = 0, z1 = 0, z2 = 0;
				project(at + fwd * 100.0f, x, y, z1);
				project(at + fwd * 1000.0f, x, y, z2);
				out.fit = FrameCheck::FitDepth(z1, 100.0f, z2, 1000.0f);
			}
			// the five depth probes of one point (its middle and kProbeSpread right, left, up and down); the middle is an anchor
			const auto probe = [&](const RE::NiPoint3& c) {
				const int first = static_cast<int>(out.probes.size());
				const float k = FrameCheck::kProbeSpread;
				for (const auto& off : { RE::NiPoint3{}, right * k, right * -k, up * k, up * -k }) {
					const auto p = c + off;
					float x = 0, y = 0, z = 0;
					project(p, x, y, z);
					out.probes.push_back({ x, y, (p - at).Dot(fwd) });
				}
				out.anchors.push_back(static_cast<std::size_t>(first));
				return first;
			};
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const float water = WaterAt(a_actors);
			for (const auto actor : a_actors) {
				if (!actor->Get3D()) continue;
				FrameCheck::ActorSight s;
				s.player = actor == pc;
				for (const auto bone : kBones) {
					const auto root = actor->Get3D();
					if (const auto node = root->GetObjectByName(bone)) s.nearestBone = std::min(s.nearestBone, node->world.translate.GetDistance(at));
				}
				// every other actor is in the way (a bystander too), except the player's own body in front of the player's own eyes
				const RE::Actor* lookPast = a_firstPerson ? pc : nullptr;
				const auto look = [&](const RE::NiPoint3& p, bool a_head, bool& inView, bool& clear, Ray::Hit* a_block) {
					float x = 0, y = 0, z = 0;
					project(p, x, y, z);
					inView = a_head ? FrameCheck::HeadOnScreen(x, y, z, p.GetDistance(at), a_minY) : FrameCheck::OnScreen(x, y, z, p.GetDistance(at));
					const auto line = inView ? Ray::SeenPast(at, p, actor, lookPast, a_block) : std::optional<bool>(false);
					clear = line.value_or(true);   // no answer from the world: trust the projection
				};
				const auto headAt = Ray::Bone(actor, "NPC Head [Head]", 0.9f);
				const auto chestAt = Ray::Bone(actor, "NPC Spine2 [Spn2]", 0.6f);
				Ray::Hit block;
				look(headAt, true, s.headInView, s.headClear, &block);
				look(chestAt, false, s.chestInView, s.chestClear, nullptr);
				// a wall or furniture well in front of the face (a footboard; not the pillow under it), or the water's surface
				const bool byThing = s.headInView && !s.headClear && block.hit && !(block.ref && block.ref->As<RE::Actor>()) &&
				                     FrameCheck::StaticHides(block.at.GetDistance(headAt));
				const bool byWater = s.headInView && FrameCheck::WaterHides(at.z, headAt.z + FrameCheck::kFaceUp, water);
				s.headWalled = byThing || byWater;
				s.headWater = byWater;
				// heads and hair have no collision the line test can hit: each nearer head and shoulders are checked instead
				const char* inTheWay = s.headInView ? HeadInTheWay(at, actor, a_actors, a_firstPerson ? pc : nullptr) : nullptr;
				s.headBlocked = inTheWay != nullptr;
				// the composition (the projection alone): the head and the hips inside the frame's margin and above the text
				s.headCut = !s.headInView;
				{
					const auto hips = Ray::Bone(actor, "NPC Pelvis [Pelv]", 0.5f);
					float x = 0, y = 0, z = 0;
					project(hips, x, y, z);
					s.pelvisCut = !FrameCheck::HeadOnScreen(x, y, z, hips.GetDistance(at), a_minY);
				}
				const char* name = actor->GetDisplayFullName();
				out.detail += fmt::format("{}{}: head {}{}{}{}{}, chest {}{}, hips {}, nearest bone {:.0f}", out.detail.empty() ? "" : "; ", name ? name : "?",
					s.headInView ? "in frame" : "out of frame", s.headInView && !s.headClear ? " but hidden" : "",
					inTheWay ? " behind the body of " : "", inTheWay ? inTheWay : "",
					byWater ? std::string(" behind the water's surface") :
					byThing ? fmt::format(" behind an object {:.0f} units in front of it", block.at.GetDistance(headAt)) : std::string(),
					s.chestInView ? "in frame" : "out of frame", s.chestInView && !s.chestClear ? " but hidden" : "", s.pelvisCut ? "out of frame" : "in frame",
					s.nearestBone);
				// the face's middle (a little above the head bone) and the chest, in front of the camera only
				const auto face = FrameCheck::Face(BodyOf(actor));
				const RE::NiPoint3 faceAt{ face.x, face.y, face.z };
				out.head.push_back(a_depth && s.headInView && (faceAt - at).Dot(fwd) > 0.0f ? probe(faceAt) : -1);
				out.chest.push_back(a_depth && s.chestInView && (chestAt - at).Dot(fwd) > 0.0f ? probe(chestAt) : -1);
				out.names.emplace_back(name && *name ? name : "?");
				out.sights.push_back(s);
			}
			// a camera inside or behind a wall: the line from the actors' middle to it is blocked (actors looked past)
			if (!out.sights.empty()) {
				RE::NiPoint3 mid{};
				for (const auto actor : a_actors) mid += Ray::Bone(actor, "NPC Spine2 [Spn2]", 0.6f);
				mid /= static_cast<float>(a_actors.size());
				out.walled = !Ray::ClearTo(mid, at, nullptr, {}).value_or(true);
				if (out.walled) out.detail += "; a wall between them and the camera";
				if (FrameCheck::CameraAtWaterLine(at.z, water)) {
					out.walled = true;
					out.detail += "; the camera at the water's surface";
				}
			}
			return out;
		}

		// the depth buffer's reads folded into what each actor shows (FrameCheck::ApplyDepth), with a note in the detail
		void Fold(Seen& a_seen, const std::vector<float>& a_read)
		{
			if (a_read.size() != a_seen.probes.size()) return;
			std::vector<float> expect;
			for (const auto& p : a_seen.probes) expect.push_back(p.expect);
			const auto lookAt = [&](int a_first) {
				return a_first < 0 ? FrameCheck::DepthLook::Unknown : FrameCheck::Look(&a_read[a_first], &expect[a_first]);
			};
			std::string notes;
			for (std::size_t i = 0; i < a_seen.sights.size(); ++i) {
				auto&      s = a_seen.sights[i];
				const auto before = s;
				const auto head = lookAt(a_seen.head[i]), chest = lookAt(a_seen.chest[i]);
				FrameCheck::ApplyDepth(s, head, chest);
				const auto& n = a_seen.names[i];
				if (head == FrameCheck::DepthLook::Covered && before.headInView) {
					const int k = a_seen.head[i];
					notes += fmt::format("{}{}'s face covered (something {:.0f} units in front of it)", notes.empty() ? "" : ", ", n, expect[k] - a_read[k]);
				} else if (before.headWalled && !s.headWalled) {
					notes += fmt::format("{}{}'s face clear (the line test's hit isn't drawn there)", notes.empty() ? "" : ", ", n);
				}
				if (before.chestInView && !s.chestInView) notes += fmt::format("{}{}'s chest covered", notes.empty() ? "" : ", ", n);
			}
			a_seen.detail += notes.empty() ? "; depth: agrees" : "; depth: " + notes;
		}

		// the verdict on the rendered camera: the lines now, the depth buffer when it can be read (a frame or two later), then
		// a_then on the game thread with the verdict, what each actor shows and how much of the cast it shows
		// (FrameCheck::ShowScore). Callers check again that their page is still up.
		using Judged = std::function<void(FrameCheck::Verdict, std::string, int)>;
		void JudgeThen(const std::vector<RE::Actor*>& a_actors, bool a_firstPerson, float a_minY, Judged a_then)
		{
			auto seen = std::make_shared<Seen>(Look(a_actors, a_firstPerson, a_minY, !a_firstPerson && Depth::Usable()));
			const auto done = [a_firstPerson, a_then](Seen& a_seen) {
				a_then(FrameCheck::Judge(a_seen.sights, a_firstPerson, a_seen.walled), a_seen.detail, FrameCheck::ShowScore(a_seen.sights));
			};
			if (seen->probes.empty()) return done(*seen);
			auto probes = seen->probes;
			auto anchors = seen->anchors;
			Depth::Read(std::move(probes), std::move(anchors), seen->fit, [seen, done](std::optional<std::vector<float>> a_read) {
				if (a_read) Fold(*seen, *a_read);
				done(*seen);
			});
		}

		// ---- the story shot: the free camera at the first spot with a clear view of every face (MainShotFree's method)
		void Place(RE::PlayerCamera* a_cam, const RE::NiPoint3& a_at, const RE::NiPoint3& a_look)
		{
			if (!a_cam->IsInFreeCameraMode()) return;
			const auto free = static_cast<RE::FreeCameraState*>(a_cam->currentState.get());
			const auto look = a_look - a_at;
			free->translation = a_at;
			free->rotation.x = std::atan2(-look.z, std::hypot(look.x, look.y));
			free->rotation.y = std::atan2(look.x, look.y);
		}

		// the tangents of half the rendered camera's horizontal and vertical view (its frustum at unit distance); a 75 degree
		// 16:9 view when the frustum doesn't look like one
		std::pair<float, float> ViewTangents()
		{
			if (const auto cam = RE::Main::WorldRootCamera()) {
				const auto& fr = cam->GetRuntimeData2().viewFrustum;
				const float h = std::max(std::abs(fr.fLeft), std::abs(fr.fRight)), v = std::max(std::abs(fr.fTop), std::abs(fr.fBottom));
				if (!fr.bOrtho && h > 0.1f && h < 5.0f && v > 0.05f && v < 5.0f) return { h, v };
			}
			const float h = std::tan(0.5f * 75.0f * 3.14159265f / 180.0f);
			return { h, h * 9.0f / 16.0f };
		}

		// the story shot's spots tried on this page, with how much each showed on screen (FrameCheck::ShowScore; -1 not yet
		// looked at): when none is good, the view goes back to the one that showed the most
		struct TriedShot
		{
			const char*  name;
			RE::NiPoint3 at, look;
			int          score = -1;
		};
		std::vector<TriedShot> g_shots;

		// the free camera held at a_at looking at a_look (entered when needed, placed again a few frames later: a camera
		// state that was just entered sets itself up on its first update); false: the free camera could not be entered
		bool Hold(std::uint64_t a_seq, const RE::NiPoint3& a_at, const RE::NiPoint3& a_look)
		{
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam) return false;
			bool entered = false;
			if (!cam->IsInFreeCameraMode()) {
				cam->ToggleFreeCameraMode(false);
				if (!cam->IsInFreeCameraMode()) {
					logger::warn("camera: framing: the free camera could not be entered; the view is left as it is");
					return false;
				}
				entered = true;
			}
			// a shot moved to another spot keeps what the first one changed (the free camera it entered is left on leaving)
			g_held.on = true;
			if (entered) {
				g_held.enteredFree = true;
				if (const auto map = RE::ControlMap::GetSingleton(); map && !g_held.pushedContext) {
					map->PushInputContext(kFreeContext);
					g_held.pushedContext = true;
				}
			}
			Place(cam, a_at, a_look);
			for (const int ms : { 50, 250, 600 }) {
				After(ms, [seq = a_seq, at = a_at, look = a_look]() {
					if (seq != g_seq || !g_held.on) return;
					const auto c = RE::PlayerCamera::GetSingleton();
					if (!c) return;
					if (!c->IsInFreeCameraMode()) {
						c->ToggleFreeCameraMode(false);
						if (!c->IsInFreeCameraMode()) return;
						g_held.enteredFree = true;
						if (const auto map = RE::ControlMap::GetSingleton(); map && !g_held.pushedContext) {
							map->PushInputContext(kFreeContext);
							g_held.pushedContext = true;
						}
					}
					Place(c, at, look);
				});
			}
			return true;
		}

		// every spot on the page looked bad on screen (or none is left): the one that showed the most, if it isn't the view now
		void BestOfBad(std::uint64_t a_seq, const std::string& a_what, FrameCheck::Verdict a_verdict, const std::string& a_detail)
		{
			const TriedShot* best = nullptr;
			for (const auto& t : g_shots)
				if (t.score >= 0 && (!best || t.score > best->score)) best = &t;
			const bool now = best && &g_shots.back() == best;
			logger::warn("camera: framing: {}: {} on screen ({}); no more spots tried on this page ({} looked at)", a_what, FrameCheck::Name(a_verdict), a_detail,
				g_shots.size());
			if (!best || now) {
				if (best) logger::info("camera: framing: the story shot stays {}: of the spots looked at it shows the most (score {})", best->name, best->score);
				return;
			}
			logger::info("camera: framing: the story shot goes back to {}: of the spots looked at it showed the most (score {}; this one {})", best->name, best->score,
				g_shots.back().score);
			Hold(a_seq, best->at, best->look);
		}

		// a_tried: the spots already tried on this page (bits), skipped; the shot is looked at on screen kVerifyMs later.
		// Each spot is a direction from the actors; the distance and aim fit every head and hip into the frame above the
		// text (FrameCheck::FitShot). false: no spot left to try
		bool Shoot(std::uint64_t a_seq, std::uint32_t a_tried = 0)
		{
			if (a_seq != g_seq) return false;
			const auto cam = RE::PlayerCamera::GetSingleton();
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto actors = Scene::Actors();
			if (!cam || !pc || actors.empty()) return false;
			if (!a_tried) g_shots.clear();
			RE::NiPoint3 centre{}, playerChest{}, partnerChest{}, partnerFacing{};
			int partners = 0;
			bool havePlayer = false;
			std::vector<FrameCheck::Vec> points;   // what must be in frame: each head (and its crown) and hips
			for (const auto a : actors) {
				const auto chest = Ray::Bone(a, "NPC Spine2 [Spn2]", 0.6f);
				centre += chest;
				const auto body = BodyOf(a);
				points.push_back(body.head);
				points.push_back(FrameCheck::Add(body.head, FrameCheck::Scale(FrameCheck::Up(body), FrameCheck::kHeadTop)));
				points.push_back(V(Ray::Bone(a, "NPC Pelvis [Pelv]", 0.5f)));
				points.push_back(body.chest);
				if (a == pc) {
					playerChest = chest;
					havePlayer = true;
				} else {
					partnerChest += chest;
					if (!partners) partnerFacing = { std::sin(a->GetAngleZ()), std::cos(a->GetAngleZ()), 0.0f };
					++partners;
				}
			}
			const float n = static_cast<float>(actors.size());
			centre /= n;
			if (partners) partnerChest /= static_cast<float>(partners);
			RE::NiPoint3 d = havePlayer && partners ? partnerChest - playerChest : RE::NiPoint3{ std::sin(pc->GetAngleZ()), std::cos(pc->GetAngleZ()), 0.0f };
			d.z = 0.0f;
			if (d.Length() < 1.0f) d = { std::sin(pc->GetAngleZ()), std::cos(pc->GetAngleZ()), 0.0f };
			d /= d.Length();
			if (!partners) partnerFacing = d * -1.0f;
			const RE::NiPoint3 s{ d.y, -d.x, 0.0f }, up{ 0.0f, 0.0f, 1.0f };
			const auto [tanH, tanV] = ViewTangents();
			const float minY = MinFaceY(g_pageWhy);
			struct Way
			{
				const char*  name;
				RE::NiPoint3 dir;
				float        wide;   // the fitted distance times this
			};
			const std::vector<Way> ways{
				{ "from the right side", s + up * 0.2f, 1.0f },
				{ "from the left side", s * -1.0f + up * 0.2f, 1.0f },
				{ "from behind the partner, right", s * 0.7f + d * 0.7f + up * 0.3f, 1.0f },
				{ "from behind the partner, left", s * -0.7f + d * 0.7f + up * 0.3f, 1.0f },
				{ "over the player's right shoulder", s * 0.7f - d * 0.7f + up * 0.3f, 1.0f },
				{ "over the player's left shoulder", s * -0.7f - d * 0.7f + up * 0.3f, 1.0f },
				// high, but not straight down: from overhead the faces were the tops of heads (the W playtest's 07 end page)
				{ "from above", s * 0.6f + up * 0.85f, 1.0f },
				// before giving up (the Y playtest: 02 F's bed frame hid both faces from the first three spots): the side the
				// partner faces, high on the other side looking down past a footboard or a body, steeper still, and farther back
				{ "where the partner faces", partnerFacing + up * 0.25f, 1.0f },
				{ "high on the left", s * -0.6f + up * 0.85f, 1.0f },
				{ "steep above, the partner's side", s * 0.2f + partnerFacing * 0.25f + up * 1.0f, 1.0f },
				{ "wide from the right", s + up * 0.35f, 1.7f },
				{ "wide from the left", s * -1.0f + up * 0.35f, 1.7f },
				{ "wide where the partner faces", partnerFacing + up * 0.4f, 1.7f },
			};
			const float water = WaterAt(actors);
			std::vector<TriedShot> spots;
			for (const auto& w : ways) {
				auto       dir = w.dir;
				const auto fit = FrameCheck::FitShot(points, V(dir), tanH, tanV, minY, 130.0f);
				RE::NiPoint3 look{ fit.look.x, fit.look.y, fit.look.z };
				dir /= std::max(dir.Length(), 1e-3f);
				RE::NiPoint3 at = look + dir * (fit.distance * w.wide);
				// over the water's surface, never at it or under it: the W playtest's 08 bath shot sat at the water line with
				// J'zargo under the surface
				if (std::isfinite(water)) at.z = std::max(at.z, water + 40.0f);
				spots.push_back({ w.name, at, look });
			}
			const TriedShot* pick = nullptr;
			const TriedShot* best = nullptr;
			const TriedShot* firstUntried = nullptr;
			int bestClear = -1;
			bool known = true;
			for (std::size_t i = 0; i < spots.size(); ++i) {
				const auto& spot = spots[i];
				if (a_tried & (1u << i)) continue;
				if (!firstUntried) firstUntried = &spot;
				const auto inside = Ray::ClearTo(centre + up * 20.0f, spot.at, nullptr, {});   // the spot isn't behind a wall or in one
				if (!inside) {
					known = false;
					break;
				}
				if (!*inside) continue;
				bool tooNear = false;
				for (const auto a : actors)
					for (const auto bone : kBones)
						if (const auto root = a->Get3D(); root && root->GetObjectByName(bone) &&
							root->GetObjectByName(bone)->world.translate.GetDistance(spot.at) < FrameCheck::kInside * 2.0f) tooNear = true;
				if (tooNear) continue;
				const int clear = FacesClearFrom(spot.at, actors);
				if (clear > bestClear) {
					bestClear = clear;
					best = &spot;
				}
				if (clear == static_cast<int>(actors.size())) {
					pick = &spot;
					break;
				}
			}
			if (!firstUntried) return false;
			const auto& use = pick ? *pick : best ? *best : *firstUntried;
			const auto tried = a_tried | (1u << static_cast<std::uint32_t>(&use - spots.data()));
			if (!Hold(a_seq, use.at, use.look)) return true;
			g_shots.push_back(use);
			// the lines above are a forecast from the bones as they are now; what the screen shows is checked after the shot
			// is placed. The V playtest's 07b swap logged "every face in clear view" over a shot of a stone wall.
			const float dist = use.at.GetDistance(use.look);
			if (!known) logger::info("camera: framing: the story shot {} ({:.0f} units; no line-of-sight check here)", use.name, dist);
			else if (pick) logger::info("camera: framing: the story shot {} ({:.0f} units; every face clear from there)", use.name, dist);
			else logger::warn("camera: framing: no spot shows every face; the story shot {} ({} of {} faces clear)", use.name, std::max(bestClear, 0), actors.size());
			After(kVerifyMs, [a_seq, tried, name = use.name]() { Verify(a_seq, tried, name); });
			return true;
		}

		int Count(std::uint32_t a_bits)
		{
			int n = 0;
			for (; a_bits; a_bits &= a_bits - 1) ++n;
			return n;
		}

		// the story shot on screen (the rendered camera, the actors where they are now): bad, the next spot is tried; after
		// kShotSpots bad ones, the one that showed the most
		void Verify(std::uint64_t a_seq, std::uint32_t a_tried, const char* a_spot)
		{
			if (a_seq != g_seq || !g_held.on || !Scene::Active()) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam || !cam->IsInFreeCameraMode()) return;
			if (NowMs() - g_handAt.load() < kHandQuietMs) return;   // the player took the camera
			JudgeThen(Scene::Actors(), false, MinFaceY(g_pageWhy), [a_seq, a_tried, a_spot](FrameCheck::Verdict verdict, std::string detail, int score) {
				if (a_seq != g_seq || !g_held.on || !Scene::Active()) return;
				const bool page = a_spot == nullptr;   // a shot held over from the last page
				const auto what = page ? std::string("the story shot held over to this page") : fmt::format("the story shot {}", a_spot);
				if (verdict == FrameCheck::Verdict::Good || verdict == FrameCheck::Verdict::NoActors) {
					logger::info("camera: framing: {}: {} on screen ({})", what, FrameCheck::Name(verdict), detail);
					return;
				}
				if (!page && !g_shots.empty()) g_shots.back().score = score;
				if (!page && Count(a_tried) >= kShotSpots) return BestOfBad(a_seq, what, verdict, detail);
				logger::info("camera: framing: {}: {} on screen ({}; score {}); {}", what, FrameCheck::Name(verdict), detail, score, page ? "aimed again" : "another spot");
				if (!Shoot(a_seq, page ? 0 : a_tried)) BestOfBad(a_seq, what, verdict, detail);
			});
		}

		void LeaveFree(const Held& a_held)
		{
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (a_held.enteredFree && cam && cam->IsInFreeCameraMode()) cam->ToggleFreeCameraMode(false);
			if (a_held.pushedContext) {
				if (const auto map = RE::ControlMap::GetSingleton()) {
					const auto& stack = map->GetRuntimeData().contextPriorityStack;
					if (!stack.empty() && stack.back() == kFreeContext) map->PopInputContext(kFreeContext);
				}
			}
		}

		// Cinematic OStim Camera films a bad shot and this build can't be asked for a new one (no CutNow): it is stopped,
		// the story shot takes the view, and COC films again when OStim's scene moves on (SceneMoved) with a fresh starting
		// shot. The player's choice to film with COC stands; only the shot that shows no one is replaced.
		void TakeOver(const std::string& a_where)
		{
			RE::Actor* partner = nullptr;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			for (const auto a : Scene::Actors())
				if (a != pc) {
					partner = a;
					break;
				}
			if (!partner) return;
			const auto id = ++g_takeIds;
			g_taken = { true, id, partner->GetHandle() };
			if (!CocCall("Stop", nullptr)) {
				g_taken = {};
				logger::warn("camera: framing: {}: CinematicOStimCamera.Stop could not be called; left alone", a_where);
				return;
			}
			logger::info("camera: framing: {}: Cinematic OStim Camera (no CutNow in this build) is stopped; the story shot holds until the scene moves on, then it films again", a_where);
			// COC leaves its free camera on its next frame; the story shot after that
			After(400, [id]() {
				if (!g_taken.on || g_taken.id != id || !Scene::Active()) return;
				Shoot(g_seq);
			});
		}

		void HandBack(const char* a_why, bool a_restart)
		{
			if (!g_taken.on) return;
			const auto taken = std::exchange(g_taken, {});
			if (g_held.on) LeaveFree(std::exchange(g_held, {}));
			if (!a_restart) {
				logger::info("camera: framing: the story shot ends ({}); Cinematic OStim Camera stays off", a_why);
				return;
			}
			logger::info("camera: framing: the story shot ends ({}); Cinematic OStim Camera films again", a_why);
			After(250, [partner = taken.partner]() {
				if (!Scene::Active() || g_taken.on) return;
				const auto p = partner.get();
				if (!p || !CocCall("Start", p.get())) logger::warn("camera: framing: Cinematic OStim Camera could not be started again");
			});
			// its new shots are watched on this page like any other (the page's own checks ended when the story shot took
			// over; the V playtest's 07b swap stayed on a wall after the scene moved on)
			g_actedThisPage = false;
			g_badStreak = 0;
			After(250 + kWatchMs, [seq = g_seq, beat = g_pageBeat]() { Check(seq, beat, "", kFirstWatch); });
		}

		// a_attempt 0 and 1: the page's own checks (a choice, an end, an effect, a transition), a moment after it shows and
		// once more. From kFirstWatch on: Cinematic OStim Camera's later cuts, every kWatchMs while the page is up (any
		// page while COC is installed); a watch acts only on two bad checks in a row and only on COC's shot.
		void Check(std::uint64_t a_seq, std::string a_beat, std::string a_why, int a_attempt)
		{
			if (a_seq != g_seq || g_actedThisPage || g_taken.on || !Scene::Active()) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam) return;
			const bool watch = a_attempt >= kFirstWatch;
			const auto where = fmt::format("{} '{}'", a_why.empty() ? "page" : a_why, a_beat);
			const auto next = [a_seq, a_beat, a_why, a_attempt]() {
				// a transition gets its second look (its clip has settled by then); only COC's cuts are watched after that
				if (a_why == "transition" ? a_attempt != 0 : !CocLoaded() || a_attempt >= kWatchLast) return;
				const int ms = a_attempt == 0 ? kSecondCheckMs - kFirstCheckMs : kWatchMs;
				After(ms, [a_seq, a_beat, a_why, attempt = a_attempt + 1]() { Check(a_seq, a_beat, a_why, attempt); });
			};
			if (Pov::Current() != "cinematic") {
				if (!watch) logger::info("camera: framing: {}: the camera selector shows an actor's eyes; left alone", where);
				return;
			}
			if (Camera::WatchState() != "none") return;   // a seat's own shot
			if (const auto ago = NowMs() - g_handAt.load(); ago < kHandQuietMs) {
				if (!watch) logger::info("camera: framing: {}: the player moved the camera {:.1f} s ago; left alone", where, ago / 1000.0);
				g_badStreak = 0;
				next();
				return;
			}
			const bool first = FirstPerson(cam);
			JudgeThen(Scene::Actors(), first, MinFaceY(a_why), [a_seq, a_beat, a_why, a_attempt, first, where, watch, next](FrameCheck::Verdict verdict, std::string detail, [[maybe_unused]] int score) {
				if (a_seq != g_seq || g_actedThisPage || g_taken.on || !Scene::Active()) return;
				const auto cam = RE::PlayerCamera::GetSingleton();
				if (verdict == FrameCheck::Verdict::Good || verdict == FrameCheck::Verdict::NoActors) {
					g_badStreak = 0;
					if (a_attempt == 1) logger::info("camera: framing: {}: {} ({}{}; {})", where, FrameCheck::Name(verdict), StateName(cam), first ? ", the player's eyes" : "", detail);
					next();
					return;
				}
				if (first) {
					if (!watch) logger::info("camera: framing: {}: {} in the player's own first-person view; left alone ({})", where, FrameCheck::Name(verdict), detail);
					return;
				}
				// a transition moves heads about by itself: a bad first look is only logged and looked at again a few seconds
				// later; bad then too, it is acted on like any page. The U playtest: 09's transition pages showed no one for
				// 7 to 19 s and were never acted on.
				if (a_why == "transition" && a_attempt == 0) {
					logger::info("camera: framing: {}: {} ({}; {}); a transition: checked again in {:.1f} s", where, FrameCheck::Name(verdict), StateName(cam), detail,
						(kSecondCheckMs - kFirstCheckMs) / 1000.0);
					next();
					return;
				}
				if (watch && ++g_badStreak < 2) {
					next();
					return;
				}
				g_actedThisPage = true;
				CocFilming([a_seq, where, verdict, detail, watch](bool a_coc) {
					if (a_seq != g_seq) return;
					const auto c = RE::PlayerCamera::GetSingleton();
					if (a_coc) {   // a new shot when this build can be asked for one (looked at again), else our shot until the scene moves on
						logger::info("camera: framing: {}: {} ({}; {}); Cinematic OStim Camera is filming", where, FrameCheck::Name(verdict), StateName(c), detail);
						AskCut(a_seq, where);
						return;
					}
					if (watch) {   // the watch is for COC's cuts; any other camera is the player's (OStim's free camera)
						g_actedThisPage = false;
						return;
					}
					logger::info("camera: framing: {}: {} ({}; {}); the story shot for this page", where, FrameCheck::Name(verdict), StateName(c), detail);
					Shoot(a_seq);
				});
			});
		}

		// Cinematic OStim Camera films a bad shot: a build with CutNow is asked for a new one, and that shot is looked at once
		// more kCutRecheckMs later (a CutNow's new pick can be as bad: a starting shot that sees neither head, the same
		// curtain); still bad, or no CutNow, or kMaxCuts asks on this page already: TakeOver
		void AskCut(std::uint64_t a_seq, const std::string& a_where)
		{
			if (g_cutAsks >= kMaxCuts || !Camera::CutNow("framing")) {
				if (g_cutAsks >= kMaxCuts) logger::info("camera: framing: {}: {} new shots asked on this page already", a_where, g_cutAsks);
				TakeOver(a_where);
				return;
			}
			++g_cutAsks;
			logger::info("camera: framing: {}: asked Cinematic OStim Camera for a new shot; looked at in {:.1f} s", a_where, kCutRecheckMs / 1000.0);
			After(kCutRecheckMs, [a_seq, a_where]() { CutRecheck(a_seq, a_where); });
		}

		void CutRecheck(std::uint64_t a_seq, std::string a_where)
		{
			if (a_seq != g_seq || g_taken.on || !Scene::Active()) return;
			const auto cam = RE::PlayerCamera::GetSingleton();
			if (!cam || Pov::Current() != "cinematic" || Camera::WatchState() != "none") return;
			if (NowMs() - g_handAt.load() < kHandQuietMs) {
				logger::info("camera: framing: {}: the new shot: the player moved the camera; left alone", a_where);
				return;
			}
			const bool first = FirstPerson(cam);
			JudgeThen(Scene::Actors(), first, MinFaceY(g_pageWhy), [a_seq, a_where, first](FrameCheck::Verdict verdict, std::string detail, [[maybe_unused]] int score) {
				if (a_seq != g_seq || g_taken.on || !Scene::Active()) return;
				if (first || verdict == FrameCheck::Verdict::Good || verdict == FrameCheck::Verdict::NoActors) {
					logger::info("camera: framing: {}: the new shot: {} ({}); watched again", a_where, FrameCheck::Name(verdict), detail);
					// its later cuts are watched on this page like any other
					g_actedThisPage = false;
					g_badStreak = 0;
					if (CocLoaded()) After(kWatchMs, [a_seq, beat = g_pageBeat]() { Check(a_seq, beat, "", kFirstWatch); });
					return;
				}
				CocFilming([a_seq, a_where, verdict, detail](bool a_coc) {
					if (a_seq != g_seq || g_taken.on) return;
					if (!a_coc) {
						logger::info("camera: framing: {}: the new shot: {} ({}); Cinematic OStim Camera stopped filming; left alone", a_where, FrameCheck::Name(verdict), detail);
						return;
					}
					logger::info("camera: framing: {}: the new shot: {} ({}); still bad after CutNow", a_where, FrameCheck::Name(verdict), detail);
					TakeOver(a_where);
				});
			});
		}
	}

	void Init()
	{
		static HandSink sink;
		if (const auto input = RE::BSInputDeviceManager::GetSingleton()) input->AddEventSink<RE::InputEvent*>(&sink);
	}

	void Page(std::uint64_t a_epoch, int a_visit, const std::string& a_beat, const std::string& a_why)
	{
		if (REL::Module::IsVR() || !Scene::Active() || a_epoch != Scene::Epoch()) return;
		if (Scene::Watching()) return;   // a watch story: the watch camera (Camera.cpp) films it
		const auto key = fmt::format("{}:{}", a_epoch, a_visit);
		if (key == g_lastPage) return;
		Release("the next page");
		g_lastPage = key;
		g_actedThisPage = false;
		g_badStreak = 0;
		g_cutAsks = 0;
		const auto seq = ++g_seq;
		g_pageBeat = a_beat;
		g_pageWhy = a_why;
		// our shot in place of Cinematic OStim Camera's holds until the scene moves on; the actors may have moved under it
		// (the V playtest's 07b swap: the same wall over the next pages), so it is looked at again on each page
		if (g_taken.on) {
			After(kFirstCheckMs, [seq]() { Verify(seq, 0, nullptr); });
			return;
		}
		// the first page after a join or swap: no camera of OStim's or COC's own start filmed the new player scene (the U
		// playtest's 07b swap kept the watch's view of the candles), so it is checked like a choice page, after the
		// cinematic camera's restart (Camera::AfterJoin, 1.5 s) has landed
		if (std::exchange(g_joinPage, false) && a_why.empty()) {
			After(kSecondCheckMs, [seq, a_beat]() { Check(seq, a_beat, "join", 1); });
			return;
		}
		// an ordinary page: the camera is the camera's business, except Cinematic OStim Camera's cuts to a wall
		if (a_why.empty()) {
			if (CocLoaded()) After(kWatchMs, [seq, a_beat]() { Check(seq, a_beat, "", kFirstWatch); });
			return;
		}
		After(kFirstCheckMs, [seq, a_beat, a_why]() { Check(seq, a_beat, a_why, 0); });
	}

	void Release(const char* a_why)
	{
		++g_seq;
		if (!g_held.on || g_taken.on) return;   // a shot in place of COC's ends when the scene moves on (SceneMoved)
		const auto held = std::exchange(g_held, {});
		LeaveFree(held);
		logger::info("camera: framing: the story shot ends ({})", a_why);
	}

	void Tick()
	{
		if (Scene::Watching()) return;
		std::vector<RE::ActorHandle> partners;
		const auto pc = RE::PlayerCharacter::GetSingleton();
		bool withPlayer = false;
		for (const auto a : Scene::Actors()) {
			if (a == pc) withPlayer = true;
			else partners.push_back(a->GetHandle());
		}
		if (withPlayer) g_partners = std::move(partners);
	}

	void SceneMoved(const std::string& a_sceneId)
	{
		if (a_sceneId.empty() || a_sceneId == g_sceneId) return;
		g_sceneId = a_sceneId;
		HandBack("the scene moved on", true);
	}

	void Joined() { g_joinPage = true; }

	void SceneEnd()
	{
		++g_seq;
		g_joinPage = false;
		g_lastPage.clear();
		g_sceneId.clear();
		HandBack("the scene ended", false);
		Depth::Release();
		if (g_held.on) {
			const auto held = std::exchange(g_held, {});
			LeaveFree(held);
			logger::info("camera: framing: the story shot ends (the scene ended)");
		}
	}

	std::vector<RE::ActorHandle> LastPartners() { return g_partners; }

	std::pair<float, float> ViewTan() { return ViewTangents(); }

	int FacesClearFrom(const RE::NiPoint3& a_at, const std::vector<RE::Actor*>& a_actors)
	{
		int clear = 0;
		for (const auto a : a_actors)
			if (a->Get3D() && Ray::SeenPast(a_at, Ray::Bone(a, "NPC Head [Head]", 0.9f), a, nullptr).value_or(false) && !HeadInTheWay(a_at, a, a_actors, nullptr))
				++clear;
		return clear;
	}

	void OnScreen(const std::vector<RE::Actor*>& a_actors, std::function<void(bool, std::string, int)> a_then)
	{
		JudgeThen(a_actors, false, FrameCheck::kTextBox, [a_then](FrameCheck::Verdict verdict, std::string detail, int score) {
			a_then(verdict == FrameCheck::Verdict::Good || verdict == FrameCheck::Verdict::NoActors, fmt::format("{} ({})", FrameCheck::Name(verdict), detail), score);
		});
	}
}
