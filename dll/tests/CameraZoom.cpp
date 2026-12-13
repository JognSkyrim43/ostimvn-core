#include "CameraZoom.h"

#include <cmath>

using OSV::Camera::detail::CocWatchZoom;

namespace
{
	bool Near(std::optional<float> a_v, float a_want) { return a_v && std::abs(*a_v - a_want) < 0.001f; }
}

int main()
{
	// the in-game failure: after the seat's start Improved Camera's zoom was -0.02 (COC's own nudge), saved -0.20
	if (!Near(CocWatchZoom(-0.02f, -0.02f, -0.2f, std::nullopt), 0.35f)) return 1;
	// a zoom a little past Improved Camera's limit (-0.17) is not enough either
	if (!Near(CocWatchZoom(-0.1f, -0.1f, -0.2f, std::nullopt), 0.35f)) return 2;
	// a normal third-person zoom is left alone, also when only the target is far out (current still zooming)
	if (CocWatchZoom(0.6f, 0.6f, -0.2f, std::nullopt)) return 3;
	if (!CocWatchZoom(0.6f, -0.2f, -0.2f, std::nullopt)) return 4;
	// the player's own zoom from before the watch wins when it is clear of the limit; a first-person one doesn't
	if (!Near(CocWatchZoom(-0.2f, -0.2f, -0.2f, 0.8f), 0.8f)) return 5;
	if (!Near(CocWatchZoom(-0.2f, -0.2f, -0.2f, -0.2f), 0.35f)) return 6;
	// a raised fMinCurrentZoom moves the limit: the zoom goes past it
	if (!Near(CocWatchZoom(0.2f, 0.2f, 0.2f, std::nullopt), 0.48f)) return 7;
	return 0;
}
