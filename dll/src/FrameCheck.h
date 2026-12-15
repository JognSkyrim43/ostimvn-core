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
// to the log. A partner's face behind another actor's head is a fault (HeadHides): the U playtest's 07 filmed the back
// of the player's head for whole pages, and the Havok line test went through it (actors' heads and hair have no
// collision a line can hit) and called the shot good.
// Placement: candidate spots around the player, nearest first, filtered by the game side (ground, walls, actors).

#include <algorithm>
#include <cmath>
#include <optional>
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
	inline bool HeadOnScreen(float a_x, float a_y, float a_z, float a_dist) { return OnScreen(a_x, a_y, a_z, a_dist) && a_y >= kTextBox; }

	// Does a head at a_near hide the face at a_far, seen from a_cam? a_near must be nearer the camera than a_far, and the
	// face must lie inside the cone the near head (with its hair, kHeadRadius) covers from the camera.
	inline constexpr float kHeadRadius = 15.0f;
	inline bool HeadHides(const Vec& a_cam, const Vec& a_near, const Vec& a_far)
	{
		const auto n = Sub(a_near, a_cam), f = Sub(a_far, a_cam);
		const float dn = Length(n), df = Length(f);
		if (dn < 1.0f || df < 1.0f || dn + kHeadRadius > df) return false;
		const float cosA = std::clamp(Dot(n, f) / (dn * df), -1.0f, 1.0f);
		return std::acos(cosA) < std::atan(kHeadRadius / dn);
	}

	// what one actor shows (the game side fills the line checks)
	struct ActorSight
	{
		bool  player = false;
		bool  headInView = false, headClear = false;
		bool  chestInView = false, chestClear = false;
		float nearestBone = 1e9f;   // the camera's distance to the nearest of the actor's bones
		bool  headBlocked = false;  // the face is behind another actor's head (HeadHides)
	};

	enum class Verdict { Good, InsideActor, Walled, PartnerOut, PartnerBehindHead, PlayerOut, NoActors };

	inline const char* Name(Verdict a_v)
	{
		switch (a_v) {
		case Verdict::Good: return "good";
		case Verdict::InsideActor: return "the camera is inside an actor";
		case Verdict::Walled: return "the camera is inside or behind a wall";
		case Verdict::PartnerOut: return "a partner's face is out of frame";
		case Verdict::PartnerBehindHead: return "a partner's face is behind another actor's head";
		case Verdict::PlayerOut: return "the player is out of frame";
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
		if (!a_firstPerson)
			for (const auto& a : a_actors)
				if (a.player && !(a.headInView || a.chestInView)) return Verdict::PlayerOut;
		return Verdict::Good;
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
