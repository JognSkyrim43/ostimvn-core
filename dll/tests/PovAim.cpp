#include "PovAim.h"

using namespace OSV::Pov::aim;

namespace
{
	bool Near(float a_a, float a_b, float a_eps = 1.0f) { return std::fabs(a_a - a_b) <= a_eps; }
}

int main()
{
	// facing +y, up +z; the partner ahead and below (a bed): the focus sits between the face and the contact area,
	// nearer the contact area lying, nearer the face standing
	Scene s{ { 0, 0, 100 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 50 }, { 0, 60, 90 }, { 0, 60, 50 }, Pose::Lying };
	const auto lying = Focus(s);
	s.pose = Pose::Standing;
	const auto standing = Focus(s);
	if (!(lying.z < standing.z)) return 1;
	if (!(standing.z < 90.0f && lying.z > 50.0f)) return 2;   // between the face and the contact midpoint

	// the focus behind the head (the head turned away, the tribbing case): the partner's face instead
	s.forward = { 0, -1, 0 };
	s.partnerHead = { 30, -20, 100 };   // the face is to the side, in view; the contact area is behind
	s.partnerContact = { 0, 80, 50 };
	s.ownContact = { 0, 40, 50 };
	s.pose = Pose::Lying;   // the mix lands at (9, 36, 65): 135 degrees off the facing
	const auto f = Focus(s);
	if (!(Near(f.x, 30) && Near(f.y, -20) && Near(f.z, 100))) return 3;

	// the clamp: straight behind or straight down never comes out; the result stays inside the cone
	const V3 fwd{ 0, 1, 0 }, up{ 0, 0, 1 };
	const auto back = Clamp({ 0, -1, 0 }, fwd, up);
	if (AngleDeg(back, fwd) > kMaxYawDeg + 0.5f) return 4;
	const auto down = Clamp({ 0, 0, -1 }, fwd, up);
	if (!Near(AngleDeg(down, fwd), kMaxPitchDownDeg)) return 5;
	if (!(down.z < 0.0f && down.y > 0.0f)) return 6;   // down and still forward, not flipped
	const auto upward = Clamp({ 0, 0.1f, 1 }, fwd, up);
	if (!Near(AngleDeg(upward, fwd), kMaxPitchUpDeg)) return 7;
	// a direction inside the cone is kept as it is
	const auto in = Clamp({ 0.3f, 1, -0.4f }, fwd, up);
	if (AngleDeg(in, { 0.3f, 1, -0.4f }) > 0.1f) return 8;
	// a tilted head (lying on the back: facing up, the head's up toward the headboard): looking toward the feet is
	// "down" in the head's frame and is clamped there, not in the world's
	const auto lyingDown = Clamp({ 0, -1, 0 }, { 0, 0, 1 }, { 0, 1, 0 });
	if (!Near(AngleDeg(lyingDown, { 0, 0, 1 }), kMaxPitchDownDeg)) return 9;
	// the mouse's yaw across +-pi is a small turn (the offset would spin the view a full circle)
	if (!Near(WrapPi(3.1f - (-3.1f)), 6.2f - 2.0f * kPi, 0.001f)) return 10;
	// a frame with no time moves nothing; a long settle never overshoots
	if (Follow(0.0f, 0.13f) != 0.0f || Follow(10.0f, 0.13f) > 1.0f) return 11;
	return 0;
}
