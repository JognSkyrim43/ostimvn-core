#pragma once

#include <algorithm>
#include <optional>

// The third-person zoom a watch needs before Cinematic OStim Camera (COC) can film it while Improved Camera is installed.
//
// Improved Camera's "fake first person" holds the camera while the third-person zoom is under its first-person limit,
// fMinCurrentZoom + 0.03 (COC 3.0 src/Camera/Director.cpp ImprovedCameraThreshold, from Improved Camera's own source).
// An OStim player scene (the seat, or one that just ended) leaves the zoom there. COC's player-scene path nudges the zoom
// to the limit + 0.15 and waits for Improved Camera to let go; its watch path checks in the same frame and gives up
// ("Watching didn't start (the camera wasn't available)"). In game, -0.02 (COC's own nudge) still failed and 0.35
// worked. So the zoom is set well past the limit before the watch is asked for, and put back when the watch ends.
namespace OSV::Camera::detail
{
	inline constexpr float kIcLimitOffset = 0.03f;   // Improved Camera: fMinCurrentZoom + 0.03
	inline constexpr float kIcClearMargin = 0.25f;   // how far past the limit counts as clearly third person
	inline constexpr float kWatchZoom = 0.35f;       // the zoom that let COC film in game

	// nullopt: leave the zoom alone. Otherwise the zoom to set: the player's own third-person zoom from before the
	// watch when that one is clear of the limit, else kWatchZoom (or the clear point when the game's minimum is unusual).
	inline std::optional<float> CocWatchZoom(float a_target, float a_current, float a_minZoom, std::optional<float> a_own)
	{
		const float clear = a_minZoom + kIcLimitOffset + kIcClearMargin;
		if (std::min(a_target, a_current) >= clear) return std::nullopt;
		if (a_own && *a_own >= clear) return *a_own;
		return std::max(kWatchZoom, clear);
	}
}
