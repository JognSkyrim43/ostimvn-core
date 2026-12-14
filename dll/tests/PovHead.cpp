#include "PovHead.h"

using namespace OSV::Pov::detail;

int main()
{
	HeadView v{ true, false, true, true, CamMode::First, 0.0f, -0.2f };
	if (!HidePlayerHead(v)) return 1;   // the player's own first person
	// R7: the free camera (a tester's orbit, OStim's free camera, tfc) renders: the head shows
	v.mode = CamMode::Free;
	if (HidePlayerHead(v)) return 2;
	v.mode = CamMode::Other;   // dialogue, furniture, any other camera state
	if (HidePlayerHead(v)) return 3;
	// third person: only under Improved Camera's limit
	v.mode = CamMode::Third;
	v.zoom = -0.2f;
	if (!HidePlayerHead(v)) return 4;
	v.zoom = 0.35f;   // COC's filming zoom, a normal third person
	if (HidePlayerHead(v)) return 5;
	// first person, but the overlay closed / a POV runs / the setting off / no Improved Camera
	v = { false, false, true, true, CamMode::First, 0.0f, -0.2f };
	if (HidePlayerHead(v)) return 6;
	v = { true, true, true, true, CamMode::First, 0.0f, -0.2f };
	if (HidePlayerHead(v)) return 7;
	v = { true, false, false, true, CamMode::First, 0.0f, -0.2f };
	if (HidePlayerHead(v)) return 8;
	v = { true, false, true, false, CamMode::First, 0.0f, -0.2f };
	if (HidePlayerHead(v)) return 9;
	return 0;
}
