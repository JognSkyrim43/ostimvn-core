#include "FrameCheck.h"

#include <limits>

int main()
{
	using namespace OSV::FrameCheck;
	if (!OnScreen(0.5f, 0.5f, 0.9f, 200.0f)) return 1;
	if (OnScreen(0.5f, 0.5f, -0.9f, 200.0f)) return 2;      // behind the camera
	if (OnScreen(0.5f, 0.02f, 0.9f, 200.0f)) return 3;      // on the very edge (07: the ceiling, heads cut off)
	if (OnScreen(0.5f, 0.5f, 0.9f, 5.0f)) return 4;         // in the camera's face
	if (OnScreen(1.4f, 0.5f, 0.9f, 200.0f)) return 5;       // off to the side
	if (HeadOnScreen(0.5f, 0.2f, 0.9f, 200.0f)) return 6;   // T 08 bath: the faces low, behind the text box
	if (!HeadOnScreen(0.5f, 0.6f, 0.9f, 200.0f)) return 7;

	ActorSight partner{ false, true, true, true, true, 120.0f }, player{ true, true, true, true, true, 90.0f };
	if (Judge({ partner, player }, false) != Verdict::Good) return 10;
	auto hidden = partner;
	hidden.headClear = hidden.chestClear = false;           // in frame but behind an arm or a top pulled over the head
	if (Judge({ hidden, player }, false) != Verdict::Good) return 11;
	auto gone = partner;
	gone.headInView = false;
	if (Judge({ gone, player }, false) != Verdict::PartnerOut) return 18;
	auto inside = player;
	inside.nearestBone = 8.0f;                              // inside the player's armour (03c)
	if (Judge({ partner, inside }, false) != Verdict::InsideActor) return 12;
	if (Judge({ partner, inside }, true) != Verdict::Good) return 13;   // Improved Camera's first person sits in the head
	auto away = player;
	away.headInView = away.chestInView = false;             // 05 dawn: the player out of frame
	if (Judge({ partner, away }, false) != Verdict::PlayerOut) return 14;
	if (Judge({ partner, away }, true) != Verdict::Good) return 15;
	if (Judge({}, false) != Verdict::NoActors) return 16;
	if (Judge({ partner, player }, false, true) != Verdict::Walled) return 17;   // 04: a textured plane across the view
	auto behind = partner;
	behind.headBlocked = true;                              // U 07: the back of the player's head fills the frame
	if (Judge({ behind, player }, false) != Verdict::PartnerBehindHead) return 19;

	// a body: the neck 10 and the upper chest 28 units under the head bone
	const auto body = [](Vec h) { return Body{ { h.x, h.y, h.z - 10 }, h, { h.x, h.y, h.z - 28 } }; };
	const auto you = body({ 0, 0, 160 }), partnerU = body({ 6, 25, 158 });
	// U 07: the camera 45 units behind the player's head, the partner's face 25 units past it, a little to the side
	if (!BodyHides({ 0, -45, 160 }, you, Face(partnerU))) return 30;
	// a side view of the same pair: both faces clear
	if (BodyHides({ 170, 12, 165 }, you, Face(partnerU))) return 31;
	// the far head never hides the near face, and a head well beside the line doesn't hide
	if (BodyHides({ 0, -45, 160 }, partnerU, Face(you))) return 32;
	if (BodyHides({ 0, -150, 160 }, you, Face(body({ 40, 30, 160 })))) return 33;
	// V 15 'confession': the camera behind the player, Mirabelle's face lower and past the shoulder: hidden (the old
	// ball around the head bone missed it), and the same face a hand further out is seen
	if (!BodyHides({ 0, -150, 165 }, you, Face(body({ 18, 40, 134 })))) return 34;
	if (BodyHides({ 0, -150, 165 }, you, Face(body({ 45, 40, 134 })))) return 35;
	// W 15 'confession': the camera behind the player at chest height, Mirabelle's face low behind the player's back, under
	// the shoulders: hidden by the torso; without the torso (only head and shoulders) it was called clear
	auto back = you;
	back.pelvis = { 0, 0, 100 };
	back.lArm = { -18, 0, 140 };
	back.rArm = { 18, 0, 140 };
	back.torso = true;
	if (!BodyHides({ 0, -150, 130 }, back, Face(body({ 5, 40, 94 })))) return 36;
	if (BodyHides({ 0, -150, 130 }, you, Face(body({ 5, 40, 94 })))) return 37;
	if (BodyHides({ 150, -10, 130 }, back, Face(body({ 5, 40, 94 })))) return 38;   // from the side: clear

	// W 14 'look': a face just above the text box but under the choice list
	if (!HeadOnScreen(0.5f, 0.3f, 0.9f, 200.0f) || HeadOnScreen(0.5f, 0.3f, 0.9f, 200.0f, kChoiceBox)) return 40;
	auto walled = partner;
	walled.headWalled = true;                               // a footboard in front of the face
	if (Judge({ walled, player }, false) != Verdict::PartnerBehindThing) return 41;
	// W 08 bath: the camera at the water line, a face under the surface; no water here
	if (!WaterHides(102.0f, 140.0f, 100.0f) || !WaterHides(140.0f, 95.0f, 100.0f) || WaterHides(140.0f, 120.0f, 100.0f)) return 42;
	if (WaterHides(102.0f, 140.0f, -std::numeric_limits<float>::infinity())) return 43;

	// the depth buffer: a value back to a distance, standard and reversed, and the two told apart
	{
		const float n = 15.0f, f = 10000.0f;
		const auto stdZ = [&](float w) { return f / (f - n) * (1.0f - n / w); };
		const auto revZ = [&](float w) { return (n * f / w - n) / (f - n); };
		const auto about = [](std::optional<float> v, float w) { return v && std::abs(*v - w) < 0.5f; };
		if (!about(LinearDepth(stdZ(200.0f), n, f, false), 200.0f) || !about(LinearDepth(stdZ(40.0f), n, f, false), 40.0f)) return 50;
		if (!about(LinearDepth(revZ(200.0f), n, f, true), 200.0f) || !about(LinearDepth(revZ(900.0f), n, f, true), 900.0f)) return 51;
		// read the wrong way, an actor 200 units away lands nowhere near itself (the anchors pick the way)
		if (const auto w = LinearDepth(stdZ(200.0f), n, f, true); w && Classify(*w, 200.0f) == DepthAt::Itself) return 52;
		if (const auto w = LinearDepth(revZ(200.0f), n, f, false); w && Classify(*w, 200.0f) == DepthAt::Itself) return 53;
		// the game's projection fitted on two points along the view axis reads a third
		const auto fit = FitDepth(stdZ(100.0f), 100.0f, stdZ(1000.0f), 1000.0f);
		if (!fit || !about(LinearDepth(stdZ(300.0f), *fit), 300.0f)) return 54;
		if (FitDepth(0.5f, 100.0f, 0.5f, 101.0f)) return 55;   // too close in depth to tell
		// texture rows run from the top, projection y from the bottom
		if (PixelOf(0.0f, 1.0f, 1920, 1080) != std::pair<std::uint32_t, std::uint32_t>{ 0, 0 }) return 56;
		if (PixelOf(1.0f, 0.0f, 1920, 1080) != std::pair<std::uint32_t, std::uint32_t>{ 1919, 1079 }) return 57;
		if (PixelOf(0.5f, 0.75f, 1920, 1080).second != 270) return 58;
	}
	// a face's five readings: a curtain or a tapestry well in front covers it; the actor's own hair or an arm on one or two
	// probes doesn't; a face not drawn there (the wall behind) is unknown, never covered
	{
		const float e[kProbes] = { 250, 250, 250, 250, 250 };
		const float curtain[kProbes] = { 80, 82, 79, 81, 80 }, hair[kProbes] = { 240, 238, 245, 250, 242 }, arm[kProbes] = { 200, 205, 250, 248, 251 };
		const float wall[kProbes] = { 900, 900, 905, 899, 902 };
		if (Look(curtain, e) != DepthLook::Covered) return 60;
		if (Look(hair, e) != DepthLook::Clear) return 61;
		if (Look(arm, e) == DepthLook::Covered) return 62;
		if (Look(wall, e) != DepthLook::Unknown) return 63;
	}
	// the depth look folded into the line checks
	{
		auto covered = partner;
		ApplyDepth(covered, DepthLook::Covered, DepthLook::Unknown);   // W 03b: the canopy curtain, no collision, called good
		if (Judge({ covered, player }, false) != Verdict::PartnerCovered) return 64;
		auto ghost = walled;                                            // a collision box the frame doesn't draw in front of the face
		ApplyDepth(ghost, DepthLook::Clear, DepthLook::Unknown);
		if (Judge({ ghost, player }, false) != Verdict::Good) return 65;
		auto wet = walled;                                              // the water's surface stays the line test's call
		wet.headWater = true;
		ApplyDepth(wet, DepthLook::Clear, DepthLook::Unknown);
		if (Judge({ wet, player }, false) != Verdict::PartnerBehindThing) return 66;
		auto behindHead = behind;                                       // another head a few units in front reads as "itself"
		ApplyDepth(behindHead, DepthLook::Clear, DepthLook::Unknown);
		if (Judge({ behindHead, player }, false) != Verdict::PartnerBehindHead) return 67;
		auto me = player;                                               // the player's head and chest behind a bedpost
		ApplyDepth(me, DepthLook::Covered, DepthLook::Covered);
		if (Judge({ partner, me }, false) != Verdict::PlayerOut) return 68;
		auto offScreen = partner;                                       // out of frame stays out of frame
		offScreen.headInView = false;
		ApplyDepth(offScreen, DepthLook::Covered, DepthLook::Unknown);
		if (Judge({ offScreen, player }, false) != Verdict::PartnerOut) return 69;
	}

	// placement: overlap, and the nearest ring first with the preferred side first
	if (!Overlaps({ 0, 0, 0 }, { 13, 0, 5 }) || Overlaps({ 0, 0, 0 }, { 60, 0, 0 }) || Overlaps({ 0, 0, 0 }, { 5, 0, 200 })) return 20;
	const auto spots = Candidates({ 0, 0, 0 }, { 1, 0, 0 });
	if (spots.empty() || std::abs(spots[0].x - 55.0f) > 0.5f || std::abs(spots[0].y) > 0.5f) return 21;
	if (Length(Sub(spots.back(), { 0, 0, 0 })) < 180.0f) return 22;
	// the navmesh height under a spot: on a sloped triangle, and off it
	const auto z = TriangleZ({ 25, 25, 0 }, { 0, 0, 0 }, { 100, 0, 0 }, { 0, 100, 100 });
	if (!z || std::abs(*z - 25.0f) > 0.01f) return 23;
	if (TriangleZ({ 80, 80, 0 }, { 0, 0, 0 }, { 100, 0, 0 }, { 0, 100, 100 })) return 24;

	// P bug 2: a scripted move (the Quiet Hour return, OStim's get-up) is not the player walking; it is checked once still
	using S = PlaceStep;
	if (NextPlaceStep(false, false, false, 0.0f, false) != S::kPrime) return 25;
	if (NextPlaceStep(true, false, false, 2.0f, false) != S::kCheck) return 26;
	if (NextPlaceStep(true, false, false, 26.0f, false) != S::kSettling) return 27;    // was "walks": never checked
	if (NextPlaceStep(true, true, true, 900.0f, false) != S::kSettling) return 28;     // a teleport after a check: again
	if (NextPlaceStep(true, false, false, 40.0f, true) != S::kPlayerWalks) return 29;
	if (NextPlaceStep(true, true, false, 1.0f, false) != S::kChecked) return 30;

	// Y: the composition. The player's chest alone in frame (the head and the hips cut) is a fault (11 fx_eye, 03b boast
	// were called good so); in the player's own eyes the player is skipped
	{
		auto chestAlone = player;
		chestAlone.headInView = false;
		chestAlone.headCut = chestAlone.pelvisCut = true;
		if (Judge({ partner, chestAlone }, false) != Verdict::Cropped) return 70;
		if (Judge({ partner, chestAlone }, true) != Verdict::Good) return 72;
		// AA 08 F 'frost-thick' (Frame Low): J'zargo's face clear with his hips under the choices, the player's head past
		// the top edge over her chest and hips: called cropped, a good shot
		auto jzargo = partner;
		jzargo.pelvisCut = true;
		auto her = player;
		her.headInView = false;
		her.headCut = true;
		if (Judge({ jzargo, her }, false) != Verdict::Good) return 71;
		// the best of bad shots: a face seen beats a face behind a body
		auto seen = partner, blocked = partner;
		blocked.headBlocked = true;
		if (ShowScore({ seen, player }) <= ShowScore({ blocked, player })) return 73;
	}

	// Y: the story shot's fit. Every head, crown and hip, seen from the fitted spot (a camera with no roll looking at the
	// fitted point, the game's pinhole projection), lands inside the frame's margin and above the text box or choices
	{
		const float tanH = std::tan(0.5f * 75.0f * 3.14159265f / 180.0f), tanV = tanH * 9.0f / 16.0f;
		const auto inFrame = [&](const Shot& s, const std::vector<Vec>& pts, float minY) {
			const Vec f = Unit(Sub(s.look, s.at), { 0, 1, 0 });
			const Vec r = Unit({ f.y, -f.x, 0.0f }, { 1, 0, 0 });
			const Vec u{ r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x };
			for (const auto& p : pts) {
				const Vec   d = Sub(p, s.at);
				const float z = Dot(d, f);
				if (!(z > 0.0f)) return false;
				const float x = 0.5f + 0.5f * Dot(d, r) / (z * tanH), y = 0.5f + 0.5f * Dot(d, u) / (z * tanV);
				if (x < kEdge || x > 1.0f - kEdge || y < minY || y > 1.0f - kEdge) return false;
			}
			return true;
		};
		// a standing pair (heads, crowns, hips) and a pair lying on a bed (02 F)
		const std::vector<Vec> standing{ { 0, 0, 120 }, { 0, 0, 135 }, { 0, 0, 95 }, { 0, 0, 160 }, { 0, 0, 175 }, { 0, 0, 100 },
			{ 0, 30, 158 }, { 0, 30, 173 }, { 0, 30, 98 } };
		const std::vector<Vec> lying{ { -60, 0, 70 }, { -75, 0, 72 }, { 20, 0, 66 }, { -40, 15, 85 }, { -55, 15, 87 }, { 35, 15, 80 } };
		const Vec dirs[] = { { 1, 0, 0.15f }, { -0.6f, 0.6f, 0.3f }, { 0.4f, -0.2f, 1.2f }, { 0.05f, 0.05f, 1.0f } };
		int n = 0;
		for (const auto& pts : { standing, lying })
			for (const auto& dir : dirs)
				for (const float minY : { kTextBox, kChoiceBox }) {
					const auto s = FitShot(pts, dir, tanH, tanV, minY, 120.0f);
					if (!inFrame(s, pts, minY)) return 74 + n % 2;
					++n;
				}
		// the old fixed spot: 150 units to the side of the standing pair's chests, aimed between chest and head, cuts the hips
		Shot old{ { 150, 15, 155 }, { 0, 15, 140 }, 150.0f };
		if (inFrame(old, standing, kChoiceBox)) return 76;
		// never nearer than asked
		if (FitShot({ { 0, 0, 100 } }, { 1, 0, 0 }, tanH, tanV, kTextBox, 140.0f).distance < 140.0f) return 77;
	}
	return 0;
}
