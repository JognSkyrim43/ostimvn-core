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
	return 0;
}
