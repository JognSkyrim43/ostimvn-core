#pragma once

// When the player's head is hidden for Improved Camera's first person (Pov.cpp; setting HideHeadFirstPerson).
//
// The head is hidden only while the rendered view is the player's own first person: Improved Camera is installed, the
// overlay shows over the player's scene, no POV runs, and the camera is first person or third person under Improved
// Camera's limit (fMinCurrentZoom + 0.03). Every other camera (the free camera: a POV, OStim's free camera, a tester's
// orbit, tfc; dialogue, furniture, any other state) shows it. R7: the head stayed hidden through a free-camera shot
// because only the first- and third-person updates looked, so the decision is now made on every camera update and poll.
namespace OSV::Pov::detail
{
	enum class CamMode { First, Third, Free, Other };

	struct HeadView
	{
		bool    overlay = false;   // the overlay shows over the player's scene
		bool    pov = false;       // a POV (the page's camera selector) runs
		bool    setting = false;   // HideHeadFirstPerson
		bool    ic = false;        // Improved Camera installed
		CamMode mode = CamMode::Other;
		float   zoom = 0.0f;       // third person: currentZoomOffset
		float   minZoom = -0.2f;   // fMinCurrentZoom
	};

	inline bool HidePlayerHead(const HeadView& a_v)
	{
		if (!a_v.overlay || a_v.pov || !a_v.setting || !a_v.ic) return false;
		if (a_v.mode == CamMode::First) return true;
		if (a_v.mode != CamMode::Third) return false;
		return a_v.zoom <= a_v.minZoom + 0.03f + 0.001f;
	}
}
