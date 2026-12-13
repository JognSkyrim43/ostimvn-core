#include "KeyCodes.h"

int main()
{
	using OSV::DikOfCode;
	// the defaults (camera C, focus V, review notes N) and the rows' ends
	if (DikOfCode("KeyC") != 0x2E || DikOfCode("KeyV") != 0x2F || DikOfCode("KeyN") != 0x31) return 1;
	if (DikOfCode("KeyQ") != 0x10 || DikOfCode("KeyP") != 0x19 || DikOfCode("KeyA") != 0x1E || DikOfCode("KeyL") != 0x26 ||
		DikOfCode("KeyZ") != 0x2C || DikOfCode("KeyM") != 0x32) return 2;
	if (DikOfCode("Digit1") != 0x02 || DikOfCode("Digit9") != 0x0A || DikOfCode("Digit0") != 0x0B) return 3;
	// not a hotkey the page accepts
	if (DikOfCode("") || DikOfCode("Keyc") || DikOfCode("KeyCC") || DikOfCode("Space") || DikOfCode("Numpad1") || DikOfCode("Digit")) return 4;
	return 0;
}
