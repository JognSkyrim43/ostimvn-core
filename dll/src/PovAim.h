#pragma once

#include <algorithm>
#include <cmath>

// Where a POV (Pov.cpp) looks: not along the head's facing (a tribbing pose on a bed showed the headboard and a wall),
// but at a focus point between the nearest partner's face and the contact area (the midpoint of the two actors'
// genital bones, else their pelvis bones). Lying poses weight it toward the contact area, standing ones toward the
// face. The direction is clamped to a cone around the head's own facing, so the view never turns into the POV actor's
// own body or flips; a focus more than kBehindDeg off the facing takes the partner's face instead. Pov.cpp follows the
// focus every frame with exponential smoothing (the point and the direction), so the view glides, never snaps, and the
// head's bob stays. Pure: no game calls (dll/tests/PovAim.cpp).
namespace OSV::Pov::aim
{
	struct V3
	{
		float x = 0.0f, y = 0.0f, z = 0.0f;
		V3 operator+(const V3& o) const { return { x + o.x, y + o.y, z + o.z }; }
		V3 operator-(const V3& o) const { return { x - o.x, y - o.y, z - o.z }; }
		V3 operator*(float s) const { return { x * s, y * s, z * s }; }
		float Dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
		V3 Cross(const V3& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
		float Length() const { return std::sqrt(Dot(*this)); }
	};

	inline V3 Norm(const V3& a_v, const V3& a_fallback = { 0.0f, 1.0f, 0.0f })
	{
		const auto l = a_v.Length();
		return l > 0.0001f ? a_v * (1.0f / l) : a_fallback;
	}

	constexpr float kPi = 3.14159265f;
	constexpr float kDeg = kPi / 180.0f;
	constexpr float kBehindDeg = 100.0f;      // a focus further off the head's facing than this is behind the head
	constexpr float kMaxYawDeg = 75.0f;       // left / right of the head's facing
	constexpr float kMaxPitchUpDeg = 50.0f;
	constexpr float kMaxPitchDownDeg = 60.0f; // further down looks into the POV actor's own chest

	enum class Pose { Unknown = 0, Standing, Low, Lying };   // as PoseClass::Pose

	// how far toward the contact area (0 = the partner's face, 1 = the contact area)
	inline float ContactWeight(Pose a_pose)
	{
		switch (a_pose) {
		case Pose::Lying: return 0.7f;
		case Pose::Low: return 0.55f;
		case Pose::Standing: return 0.25f;   // standing / kissing: mostly the face
		default: return 0.45f;
		}
	}

	struct Scene
	{
		V3   eye;            // the camera's place
		V3   forward;        // the head's own facing (unit)
		V3   up;             // the head's up (unit)
		V3   ownContact;     // the POV actor's genital bone, else pelvis
		V3   partnerHead;
		V3   partnerContact;
		Pose pose = Pose::Unknown;
	};

	inline float AngleDeg(const V3& a_a, const V3& a_b)
	{
		const float c = std::clamp(Norm(a_a).Dot(Norm(a_b)), -1.0f, 1.0f);
		return std::acos(c) / kDeg;
	}

	// the point to look at
	inline V3 Focus(const Scene& a_s)
	{
		const auto contact = (a_s.ownContact + a_s.partnerContact) * 0.5f;
		const float w = ContactWeight(a_s.pose);
		const auto p = a_s.partnerHead * (1.0f - w) + contact * w;
		if (AngleDeg(p - a_s.eye, a_s.forward) > kBehindDeg) return a_s.partnerHead;
		return p;
	}

	// a_dir kept within the cone around the head's facing (yaw / pitch in the head's frame); unit result
	inline V3 Clamp(const V3& a_dir, const V3& a_forward, const V3& a_up)
	{
		const auto up = Norm(a_up, { 0.0f, 0.0f, 1.0f });
		const auto fwd = Norm(a_forward - up * a_forward.Dot(up));
		const auto right = Norm(fwd.Cross(up), { 1.0f, 0.0f, 0.0f });
		const auto d = Norm(a_dir, fwd);
		float yaw = std::atan2(d.Dot(right), d.Dot(fwd));
		float pitch = std::asin(std::clamp(d.Dot(up), -1.0f, 1.0f));
		yaw = std::clamp(yaw, -kMaxYawDeg * kDeg, kMaxYawDeg * kDeg);
		pitch = std::clamp(pitch, -kMaxPitchDownDeg * kDeg, kMaxPitchUpDeg * kDeg);
		const float c = std::cos(pitch);
		return Norm(fwd * (c * std::cos(yaw)) + right * (c * std::sin(yaw)) + up * std::sin(pitch), fwd);
	}

	// the direction the POV looks: at the focus, clamped
	inline V3 Direction(const Scene& a_s)
	{
		return Clamp(Focus(a_s) - a_s.eye, a_s.forward, a_s.up);
	}

	// exponential smoothing: the share of the way to the target after a_dt seconds with time constant a_tau
	inline float Follow(float a_dt, float a_tau)
	{
		if (a_dt <= 0.0f) return 0.0f;
		if (a_tau <= 0.0001f) return 1.0f;
		return 1.0f - std::exp(-a_dt / a_tau);
	}

	inline V3 Lerp(const V3& a_a, const V3& a_b, float a_t) { return a_a + (a_b - a_a) * a_t; }

	// an angle difference in (-pi, pi]: a yaw that crosses +-pi is a small turn, not a full circle
	inline float WrapPi(float a_r)
	{
		while (a_r > kPi) a_r -= 2.0f * kPi;
		while (a_r <= -kPi) a_r += 2.0f * kPi;
		return a_r;
	}
}
