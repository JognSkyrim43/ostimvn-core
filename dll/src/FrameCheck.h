#pragma once
// The pure parts of the story-page framing check (Framing.cpp) and of the after-story placement (EndPlacement.cpp),
// unit-tested in dll/tests/FrameCheck.cpp. No CommonLib here.
//
// Framing: does the rendered camera show the actors? A point is in frame when the game's own projection puts it in front
// of the camera and on the screen with a margin (not on the very edge). A verdict is drawn from what each actor shows:
//  - the camera is inside an actor (a bone nearer than kInside), except the player's own head in a first-person view,
//    or inside / behind a wall (a line from the actors to the camera is blocked: from inside a wall a ray sees nothing)
//  - every partner's head must be in frame (the face is what the page's text talks to), above the text box
//  - the player (third person or a free camera) must show the head or the chest
// "In frame but hidden" (no clear line) is no fault: arms and clothes cross a face in ordinary animations. It only goes
// to the log, unless a wall or furniture stands well in front of the face (StaticHides) or the water's surface is between
// (WaterHides). A partner's face behind another actor's head, shoulders or torso is a fault (BodyHides): the U playtest's 07
// filmed the back of the player's head for whole pages, and the Havok line test went through it (actors' heads and hair
// have no collision a line can hit) and called the shot good.
// The depth buffer (Depth.cpp; DepthLook below) adds what no line sees: a curtain, a tapestry, hair or clutter drawn well in
// front of a face covers it (PartnerCovered). When the buffer can't be read on a setup, the lines alone decide.
// Placement: candidate spots around the player, nearest first, filtered by the game side (ground, walls, actors).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace OSV::FrameCheck
{
	struct Vec
	{
		float x = 0, y = 0, z = 0;
	};
	inline Vec   Sub(const Vec& a, const Vec& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline float Length(const Vec& a) { return std::sqrt(Dot(a, a)); }

	inline constexpr float kEdge = 0.05f;       // of the screen: a point on the very edge is out
	inline constexpr float kNear = 15.0f;       // nearer than this is "in the camera's face", not framed
	inline constexpr float kFar = 3000.0f;
	inline constexpr float kInside = 18.0f;     // a bone this near the camera: the camera is inside that body

	// a point projected by the game's camera (NiCamera::WorldPtToScreenPt3 with the port 0..1): x, y on the screen,
	// z > 0 in front; a_dist its distance from the camera
	inline bool OnScreen(float a_x, float a_y, float a_z, float a_dist)
	{
		if (!(a_z > 0.0f) || a_dist < kNear || a_dist > kFar) return false;
		return a_x >= kEdge && a_x <= 1.0f - kEdge && a_y >= kEdge && a_y <= 1.0f - kEdge;
	}

	// A face in the bottom quarter of the screen sits under the story's text box and beside its portraits: not in frame.
	// The T playtest: 08's bath shot had both heads just above the bottom edge (the bodies under the water, the faces
	// behind the text) and the check called it good. Projection y runs from 0 at the bottom to 1 at the top.
	inline constexpr float kTextBox = 0.25f;
	// With a choice prompt the choice list stands over the text box, to about a third of the screen's height: the W
	// playtest's 14 'look' had both heads just above the text box, under the choices and behind a footboard, called good.
	inline constexpr float kChoiceBox = 0.36f;
	inline bool HeadOnScreen(float a_x, float a_y, float a_z, float a_dist, float a_minY = kTextBox)
	{
		return OnScreen(a_x, a_y, a_z, a_dist) && a_y >= a_minY;
	}

	// Does another actor's head or upper body hide a face, seen from a_cam? The nearer actor is two capsules: the head (from
	// the neck bone through the head bone to the top of the skull, with hair) and the shoulders (from the upper chest to
	// the neck). The face is the point a little above the head bone. A capsule hides the face when the line from the
	// camera to the face passes through it at a point well in front of the face. The U playtest's 07 filmed the back of
	// the player's head; the V playtest's 15 'confession' had Mirabelle's face behind the player's head, bun and shoulder
	// while the old test (a 15-unit ball around the head bone, which sits at the base of the skull) called it clear.
	inline constexpr float kHeadRadius = 14.0f;      // the head with its hair, around the neck-to-crown line
	inline constexpr float kHeadTop = 15.0f;         // the crown above the head bone, along the neck-to-head line
	inline constexpr float kShoulderRadius = 17.0f;  // the shoulders and neck, around the chest-to-neck line
	inline constexpr float kFaceUp = 6.0f;           // the face's middle above the head bone
	inline constexpr float kInFront = 8.0f;          // the capsule must cross the line this far in front of the face

	inline Vec Add(const Vec& a, const Vec& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	inline Vec Scale(const Vec& a, float k) { return { a.x * k, a.y * k, a.z * k }; }
	inline Vec Unit(const Vec& a, const Vec& a_else)
	{
		const float l = Length(a);
		return l > 1e-3f ? Scale(a, 1.0f / l) : a_else;
	}

	// The torso under the shoulders (pelvis to upper chest) and the shoulders' width (upper arm to upper arm) hide a face
	// too: the W playtest's 15 'confession' filmed Mirabelle behind the player's back from chest height, called clear.
	inline constexpr float kTorsoRadius = 15.0f;
	inline constexpr float kArmsRadius = 9.0f;

	// the bones one actor's occluders and face are drawn from (a_neck: the neck bone, or the head lowered when missing;
	// torso: pelvis and upper arms were read)
	struct Body
	{
		Vec  neck, head, chest;
		Vec  pelvis{}, lArm{}, rArm{};
		bool torso = false;
	};
	inline Vec Up(const Body& a_b) { return Unit(Sub(a_b.head, a_b.neck), { 0, 0, 1 }); }
	inline Vec Face(const Body& a_b) { return Add(a_b.head, Scale(Up(a_b), kFaceUp)); }

	// the nearest approach of segments p0-p1 and q0-q1: the distance and where on p (0..1)
	inline float SegmentGap(const Vec& p0, const Vec& p1, const Vec& q0, const Vec& q1, float& a_s)
	{
		const Vec   d1 = Sub(p1, p0), d2 = Sub(q1, q0), r = Sub(p0, q0);
		const float a = Dot(d1, d1), e = Dot(d2, d2), f = Dot(d2, r);
		float s = 0.0f, t = 0.0f;
		if (a <= 1e-6f && e <= 1e-6f) {
			a_s = 0.0f;
			return Length(r);
		}
		if (a <= 1e-6f) {
			t = std::clamp(f / e, 0.0f, 1.0f);
		} else {
			const float c = Dot(d1, r);
			if (e <= 1e-6f) {
				s = std::clamp(-c / a, 0.0f, 1.0f);
			} else {
				const float b = Dot(d1, d2), den = a * e - b * b;
				s = den > 1e-6f ? std::clamp((b * f - c * e) / den, 0.0f, 1.0f) : 0.0f;
				t = (b * s + f) / e;
				if (t < 0.0f) {
					t = 0.0f;
					s = std::clamp(-c / a, 0.0f, 1.0f);
				} else if (t > 1.0f) {
					t = 1.0f;
					s = std::clamp((b - c) / a, 0.0f, 1.0f);
				}
			}
		}
		a_s = s;
		return Length(Sub(Add(p0, Scale(d1, s)), Add(q0, Scale(d2, t))));
	}

	// does a_near's head or shoulders hide the face a_face, seen from a_cam?
	inline bool BodyHides(const Vec& a_cam, const Body& a_near, const Vec& a_face)
	{
		const float df = Length(Sub(a_face, a_cam));
		if (df < 1.0f) return false;
		const auto crosses = [&](const Vec& q0, const Vec& q1, float a_radius) {
			float s = 0.0f;
			const float gap = SegmentGap(a_cam, a_face, q0, q1, s);
			return gap < a_radius && s * df < df - kInFront;
		};
		const Vec crown = Add(a_near.head, Scale(Up(a_near), kHeadTop));
		if (crosses(a_near.neck, crown, kHeadRadius) || crosses(a_near.chest, a_near.neck, kShoulderRadius)) return true;
		return a_near.torso && (crosses(a_near.pelvis, a_near.chest, kTorsoRadius) || crosses(a_near.lArm, a_near.rArm, kArmsRadius));
	}

	// A wall or furniture the line to a face hits this far or more in front of the face hides it (a footboard, a bed
	// post, a table). Nearer than that it is what the head rests on or against (a pillow, the bed, a chair's back).
	inline constexpr float kBlockGap = 30.0f;
	inline bool StaticHides(float a_hitToFace) { return a_hitToFace >= kBlockGap; }

	// The water's surface: a camera in the band around it films the surface edge-on (the T and W playtests' 08 bath: J'zargo
	// at the water line, barely seen), and a face on the other side of the surface from the camera is hidden.
	// a_water: not finite when there is no water here.
	inline constexpr float kWaterBand = 10.0f;
	inline bool CameraAtWaterLine(float a_camZ, float a_water) { return std::isfinite(a_water) && std::abs(a_camZ - a_water) < kWaterBand; }
	inline bool WaterHides(float a_camZ, float a_faceZ, float a_water)
	{
		if (!std::isfinite(a_water)) return false;
		return CameraAtWaterLine(a_camZ, a_water) || (a_camZ > a_water) != (a_faceZ > a_water);
	}

	// ---- the depth buffer: what the rendered frame shows at a face (Depth.cpp reads the pixels)
	// Havok lines miss what has no collision: curtains, tapestries, hair, small clutter at the lens. The rendered frame's
	// depth at the face's pixels does not: a surface well nearer than the face covers it. Each face is read at its middle
	// and four points around it (kProbeSpread units right, left, up and down); a majority decides.
	inline constexpr float kProbeSpread = 6.0f;
	inline constexpr float kDepthBehind = 15.0f;   // a reading this far behind the point: nothing of the actor drawn there
	inline constexpr int   kProbes = 5;

	// the depth buffer's value (0..1) as a distance along the view axis. a_reversed: 1 at the near plane, 0 at the far
	// one (some renderers and post-process injectors flip it). nullopt: the value isn't a depth between the planes.
	inline std::optional<float> LinearDepth(float a_d, float a_near, float a_far, bool a_reversed)
	{
		if (!std::isfinite(a_d) || !(a_near > 0.0f) || !(a_far > a_near)) return std::nullopt;
		const float den = a_reversed ? a_near + a_d * (a_far - a_near) : a_far - a_d * (a_far - a_near);
		if (!(den > 0.0f)) return std::nullopt;
		return a_near * a_far / den;
	}

	// a point's pixel in a a_width x a_height texture; projection y runs from 0 at the bottom, texture rows from the top
	inline std::pair<std::uint32_t, std::uint32_t> PixelOf(float a_x, float a_y, std::uint32_t a_width, std::uint32_t a_height)
	{
		const auto clampTo = [](float v, std::uint32_t n) {
			return static_cast<std::uint32_t>(std::clamp(v * static_cast<float>(n), 0.0f, static_cast<float>(n - 1)));
		};
		return { clampTo(a_x, a_width), clampTo(1.0f - a_y, a_height) };
	}

	// one reading (linear) against the depth the point itself would have: nearer by kBlockGap or more is something in
	// front of it (an arm or the actor's own hair stays under that); within the band it is the actor; farther, nothing
	// of the actor is drawn there
	enum class DepthAt { Covered, Itself, Beyond };
	inline DepthAt Classify(float a_read, float a_expect)
	{
		if (a_read < a_expect - kBlockGap) return DepthAt::Covered;
		if (a_read > a_expect + kDepthBehind) return DepthAt::Beyond;
		return DepthAt::Itself;
	}

	// what the depth buffer says about one face (kProbes readings): a majority covered, a majority the face, else unknown
	enum class DepthLook { Unknown, Clear, Covered };
	inline DepthLook Look(const float* a_read, const float* a_expect, int a_n = kProbes)
	{
		int covered = 0, itself = 0;
		for (int i = 0; i < a_n; ++i) {
			const auto c = Classify(a_read[i], a_expect[i]);
			covered += c == DepthAt::Covered;
			itself += c == DepthAt::Itself;
		}
		if (covered * 2 > a_n) return DepthLook::Covered;
		if (itself * 2 > a_n) return DepthLook::Clear;
		return DepthLook::Unknown;
	}

	// The game's own projection as a depth curve, when the frustum's planes aren't the ones the renderer used: a perspective
	// projection's depth is z = a + b / w (w the distance along the view axis), so two points' projected z and w give a and
	// b. nullopt: the points are too close in depth to tell.
	struct DepthFit
	{
		float a = 0, b = 0;
	};
	inline std::optional<DepthFit> FitDepth(float a_z1, float a_w1, float a_z2, float a_w2)
	{
		if (!(std::abs(a_w1 - a_w2) > 5.0f) || !(a_w1 > 0.0f) || !(a_w2 > 0.0f)) return std::nullopt;
		const float a = (a_z1 * a_w1 - a_z2 * a_w2) / (a_w1 - a_w2);
		const float b = a_z1 * a_w1 - a * a_w1;
		if (!std::isfinite(a) || !std::isfinite(b) || std::abs(b) < 1e-6f) return std::nullopt;
		return DepthFit{ a, b };
	}
	inline std::optional<float> LinearDepth(float a_d, const DepthFit& a_fit)
	{
		const float den = a_d - a_fit.a;
		if (!std::isfinite(a_d) || std::abs(den) < 1e-9f) return std::nullopt;
		const float w = a_fit.b / den;
		if (!(w > 0.0f) || !std::isfinite(w)) return std::nullopt;
		return w;
	}

	// Is the buffer read the right way? Anchors are points on the actors (each face's and chest's middle): the buffer is
	// trusted only once some anchor reads as itself. a_linear: the anchors' readings with one way of reading; returns how
	// many read as themselves.
	inline int AnchorsMatching(const std::vector<std::optional<float>>& a_linear, const std::vector<float>& a_expect)
	{
		int n = 0;
		for (std::size_t i = 0; i < a_linear.size() && i < a_expect.size(); ++i)
			if (a_linear[i] && Classify(*a_linear[i], a_expect[i]) == DepthAt::Itself) ++n;
		return n;
	}

	// what one actor shows (the game side fills the line checks)
	struct ActorSight
	{
		bool  player = false;
		bool  headInView = false, headClear = false;
		bool  chestInView = false, chestClear = false;
		float nearestBone = 1e9f;   // the camera's distance to the nearest of the actor's bones
		bool  headBlocked = false;  // the face is behind another actor's head, shoulders or torso (BodyHides)
		bool  headWalled = false;   // the face is behind a wall, furniture (StaticHides) or the water's surface (WaterHides)
		bool  headWater = false;    // ... of which the water's surface
		bool  headCovered = false;  // the depth buffer: something drawn well in front of the face
		// the composition: the head or the pelvis projects outside the frame's margin or under the text box / choices
		// (the projection alone, whatever covers it). The Y playtest: 11 fx_eye (the bedspread, the player cut at the top)
		// and 03b boast (the player cropped) were called good with the player's chest alone in frame. Judge counts only
		// that: the player's chest alone (see Cropped there).
		bool  headCut = false, pelvisCut = false;
	};

	// The depth buffer's look at a face and chest folded into the line checks. Covered: the face is hidden (a partner's)
	// or out of frame (the player's head or chest). Clear: a Havok hit "in front of the face" was a collision shape not
	// drawn there, so it no longer hides the face. A Clear never cancels BodyHides: another actor's head a few units in
	// front of the face reads as "itself" too.
	inline void ApplyDepth(ActorSight& a_s, DepthLook a_head, DepthLook a_chest)
	{
		if (a_s.headInView && a_head == DepthLook::Covered) {
			if (a_s.player) a_s.headInView = false;
			else a_s.headCovered = true;
		}
		if (a_s.headInView && a_head == DepthLook::Clear && a_s.headWalled && !a_s.headWater) a_s.headWalled = false;
		if (a_s.player && a_s.chestInView && a_chest == DepthLook::Covered) a_s.chestInView = false;
	}

	enum class Verdict { Good, InsideActor, Walled, PartnerOut, PartnerBehindHead, PartnerBehindThing, PlayerOut, NoActors, PartnerCovered, Cropped };

	inline const char* Name(Verdict a_v)
	{
		switch (a_v) {
		case Verdict::Good: return "good";
		case Verdict::InsideActor: return "the camera is inside an actor";
		case Verdict::Walled: return "the camera is inside or behind a wall";
		case Verdict::PartnerOut: return "a partner's face is out of frame";
		case Verdict::PartnerBehindHead: return "a partner's face is behind another actor's head or body";
		case Verdict::PartnerBehindThing: return "a partner's face is behind furniture, a wall or the water's surface";
		case Verdict::PlayerOut: return "the player is out of frame";
		case Verdict::PartnerCovered: return "a partner's face is covered on screen (the depth buffer: something drawn in front of it)";
		case Verdict::Cropped: return "the player is cropped (the chest alone in frame: the head and the hips out of frame or under the text)";
		default: return "no actors";
		}
	}

	// a_firstPerson: the view is the player's own eyes (Improved Camera): the player isn't expected in frame.
	// a_walled: a line from the actors to the camera hits a wall (a camera inside a wall sees through it from there)
	inline Verdict Judge(const std::vector<ActorSight>& a_actors, bool a_firstPerson, bool a_walled = false)
	{
		if (a_actors.empty()) return Verdict::NoActors;
		if (a_walled && !a_firstPerson) return Verdict::Walled;
		for (const auto& a : a_actors)
			if (a.nearestBone < kInside && !(a.player && a_firstPerson)) return Verdict::InsideActor;
		for (const auto& a : a_actors)
			if (!a.player && !a.headInView) return Verdict::PartnerOut;
		for (const auto& a : a_actors)
			if (!a.player && a.headBlocked) return Verdict::PartnerBehindHead;
		for (const auto& a : a_actors)
			if (!a.player && a.headWalled) return Verdict::PartnerBehindThing;
		for (const auto& a : a_actors)
			if (!a.player && a.headCovered) return Verdict::PartnerCovered;
		if (!a_firstPerson)
			for (const auto& a : a_actors)
				if (a.player && !(a.headInView || a.chestInView)) return Verdict::PlayerOut;
		// Cropped: the player's chest alone (the head and the hips both cut), the Y playtest's two cases. A partner's
		// face is the rules above; a partner's hips under the text and the player's head past the top edge over a body
		// that reads (chest and hips) are ordinary composition: the AA playtest's 08 F 'frost-thick' (J'zargo's face
		// clear, his hips under the choices, the player's head past the top with her chest and hips in frame) was
		// called cropped, and so were 11 more of the run's 12 cropped verdicts (in each every partner's head was in frame
		// and behind no body).
		if (!a_firstPerson)
			for (const auto& a : a_actors)
				if (a.player && a.headCut && a.pelvisCut) return Verdict::Cropped;
		return Verdict::Good;
	}

	// How much of the cast a shot shows, to keep the best of several bad shots: per actor 2 for a face in frame and seen
	// (no body, wall, furniture or cover in front), 1 for a face in frame behind something, 1 for the hips in frame.
	// A camera inside an actor shows nothing worth keeping.
	inline int ShowScore(const std::vector<ActorSight>& a_actors)
	{
		int n = 0;
		for (const auto& a : a_actors) {
			if (a.nearestBone < kInside) return 0;
			if (a.headInView) n += a.headBlocked || a.headWalled || a.headCovered ? 1 : 2;
			if (!a.pelvisCut) n += 1;
		}
		return n;
	}

	// ---- the story shot's distance and aim: every point (the heads with their crowns, the hips) inside the frame's
	// margin and above the text box. a_dir: the direction from the actors to the camera. a_tanH, a_tanV: the tangent of
	// half the horizontal and vertical field of view. a_minY: the lowest a point may sit (kTextBox, kChoiceBox). The
	// camera stands back along a_dir from the points' middle, a little lower, looking along -a_dir, so their middle lands
	// in the middle of the band between a_minY and the top margin.
	struct Shot
	{
		Vec   at, look;
		float distance = 0;
	};
	inline constexpr float kFitSlack = 0.8f;   // of the band: room for bones that move with the animation
	inline Shot FitShot(const std::vector<Vec>& a_points, const Vec& a_dir, float a_tanH, float a_tanV, float a_minY, float a_minDist)
	{
		Shot out;
		if (a_points.empty() || !(a_tanH > 0.0f) || !(a_tanV > 0.0f)) return out;
		Vec mid{};
		for (const auto& p : a_points) mid = Add(mid, p);
		mid = Scale(mid, 1.0f / static_cast<float>(a_points.size()));
		// the camera's axes looking along -a_dir: right is level, up is square to both
		const Vec fwd = Scale(Unit(a_dir, { 0, -1, 0 }), -1.0f);
		const Vec right = Unit({ fwd.y, -fwd.x, 0.0f }, { 1, 0, 0 });
		const Vec up{ right.y * fwd.z - right.z * fwd.y, right.z * fwd.x - right.x * fwd.z, right.x * fwd.y - right.y * fwd.x };
		float r0 = 1e9f, r1 = -1e9f, u0 = 1e9f, u1 = -1e9f, nearest = 0.0f;
		for (const auto& p : a_points) {
			const Vec d = Sub(p, mid);
			r0 = std::min(r0, Dot(d, right));
			r1 = std::max(r1, Dot(d, right));
			u0 = std::min(u0, Dot(d, up));
			u1 = std::max(u1, Dot(d, up));
			nearest = std::max(nearest, -Dot(d, fwd));   // how far a point stands out toward the camera
		}
		const Vec   centre = Add(mid, Add(Scale(right, (r0 + r1) * 0.5f), Scale(up, (u0 + u1) * 0.5f)));
		const float bandV = (1.0f - kEdge - a_minY) * kFitSlack, bandH = (1.0f - 2.0f * kEdge) * kFitSlack;
		// at distance w the screen spans 2 w tan: the box's height must fit bandV of it, its width bandH, at the distance
		// of the point nearest the camera
		const float need = std::max((u1 - u0) / (bandV * 2.0f * a_tanV), (r1 - r0) / (bandH * 2.0f * a_tanH));
		out.distance = std::max(a_minDist, need + nearest);
		const float w = out.distance;
		// the band's middle sits (a_minY + 1 - kEdge) / 2 up the screen: the camera is lowered that much along its up,
		// looking the same way (aiming lower instead turns a steep camera about its vertical and loses the fit)
		const float lift = ((a_minY + 1.0f - kEdge) * 0.5f - 0.5f) * 2.0f * w * a_tanV;
		out.look = Sub(centre, Scale(up, lift));
		out.at = Sub(out.look, Scale(fwd, w));
		return out;
	}

	// ---- placement after a story
	inline constexpr float kOverlap = 40.0f;     // another actor's centre this near (horizontally): the player stands in them
	inline constexpr float kOverlapZ = 90.0f;
	inline constexpr float kWallAhead = 60.0f;   // a wall this near in front of the player's face

	inline bool Overlaps(const Vec& a_player, const Vec& a_other)
	{
		return std::hypot(a_player.x - a_other.x, a_player.y - a_other.y) < kOverlap && std::abs(a_player.z - a_other.z) < kOverlapZ;
	}

	// spots on rings around a_at, nearest ring first; on each ring the spot nearest a_prefer's direction first
	// (a_prefer: a unit planar direction, e.g. away from the actor the player stands in; zero = no preference)
	inline std::vector<Vec> Candidates(const Vec& a_at, const Vec& a_prefer)
	{
		constexpr float kRings[] = { 55.0f, 80.0f, 110.0f, 145.0f, 185.0f };
		constexpr int   kSteps = 16;
		std::vector<Vec> out;
		for (const float r : kRings) {
			std::vector<std::pair<float, Vec>> ring;
			for (int i = 0; i < kSteps; ++i) {
				const float a = 2.0f * 3.14159265f * static_cast<float>(i) / kSteps;
				const Vec   dir{ std::sin(a), std::cos(a), 0.0f };
				ring.emplace_back(-Dot(dir, a_prefer), Vec{ a_at.x + dir.x * r, a_at.y + dir.y * r, a_at.z });
			}
			std::stable_sort(ring.begin(), ring.end(), [](const auto& l, const auto& r2) { return l.first < r2.first; });
			for (const auto& [_, v] : ring) out.push_back(v);
		}
		return out;
	}

	// One step of the after-story watch (EndPlacement.cpp Step), once a second for kWindow after OStim's end. The first
	// step notes the spot. A move between steps with the player's own movement keys held: the player walks, their spot
	// is theirs. Any other move (OStim's get-up, a destination's return trip, a MoveTo settling onto the floor): the new
	// spot is checked once it holds still. The P playtest: every scripted move of 8 to 300 units counted as walking, so
	// no story end was ever checked.
	inline constexpr float kStill = 8.0f;   // moved less than this between steps: the player stands
	enum class PlaceStep { kPrime, kCheck, kSettling, kPlayerWalks, kChecked };
	inline PlaceStep NextPlaceStep(bool a_primed, bool a_checked, bool a_otherCell, float a_moved, bool a_movementKeys)
	{
		if (!a_primed) return PlaceStep::kPrime;
		if (a_otherCell || a_moved >= kStill) return a_movementKeys && !a_otherCell ? PlaceStep::kPlayerWalks : PlaceStep::kSettling;
		return a_checked ? PlaceStep::kChecked : PlaceStep::kCheck;
	}

	// the height of triangle a-b-c above the point's x, y (planar barycentric), when the point lies on it
	inline std::optional<float> TriangleZ(const Vec& a_p, const Vec& a_a, const Vec& a_b, const Vec& a_c)
	{
		const float det = (a_b.y - a_c.y) * (a_a.x - a_c.x) + (a_c.x - a_b.x) * (a_a.y - a_c.y);
		if (std::abs(det) < 1e-4f) return std::nullopt;
		const float l1 = ((a_b.y - a_c.y) * (a_p.x - a_c.x) + (a_c.x - a_b.x) * (a_p.y - a_c.y)) / det;
		const float l2 = ((a_c.y - a_a.y) * (a_p.x - a_c.x) + (a_a.x - a_c.x) * (a_p.y - a_c.y)) / det;
		const float l3 = 1.0f - l1 - l2;
		constexpr float e = -1e-4f;
		if (l1 < e || l2 < e || l3 < e) return std::nullopt;
		return l1 * a_a.z + l2 * a_b.z + l3 * a_c.z;
	}
}
