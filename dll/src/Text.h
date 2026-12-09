#pragma once

#include <algorithm>
#include <cctype>
#include <string>

namespace OSV::Text
{
	// ASCII lower case with the C locale's tolower, byte by byte (scene ids, file extensions, setting keys)
	inline std::string Lower(std::string a_s)
	{
		std::ranges::transform(a_s, a_s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return a_s;
	}
}
