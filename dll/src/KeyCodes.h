#pragma once
// The page's hotkeys are KeyboardEvent codes ("KeyC", "Digit1": Settings.cpp ReviewKeyValid). The game's input sees
// DirectInput scan codes. DikOfCode maps one to the other so the DLL can hear the camera and focus keys while the page
// has no keyboard (cursor off) and pass them on (View.cpp). Unit-tested in dll/tests/KeyCodes.cpp.
#include <cstdint>
#include <string_view>

namespace OSV
{
	// DIK_* for "KeyA".."KeyZ" and "Digit0".."Digit9"; 0 for anything else
	inline std::uint32_t DikOfCode(std::string_view a_code)
	{
		// DirectInput scan codes in A..Z order
		constexpr std::uint8_t letters[26] = { 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
			0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C };
		if (a_code.size() == 4 && a_code.starts_with("Key") && a_code[3] >= 'A' && a_code[3] <= 'Z') return letters[a_code[3] - 'A'];
		if (a_code.size() == 6 && a_code.starts_with("Digit") && a_code[5] >= '0' && a_code[5] <= '9')
			return a_code[5] == '0' ? 0x0B : static_cast<std::uint32_t>(a_code[5] - '1' + 0x02);
		return 0;
	}
}
