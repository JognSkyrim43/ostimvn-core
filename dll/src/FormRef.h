#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace OSV
{
	// "<plugin>|<local form id in hex>", as packs, quests.json and the overlay write a form ("Skyrim.esm|0A2C8E").
	struct FormRef
	{
		std::string plugin;
		std::uint32_t local = 0;
	};

	// Split a form ref without touching the game: no '|', or a hex part std::stoul rejects (empty, not hex, more than
	// 32 bits) -> nullopt. stoul's leniency stays (leading spaces, "0x", trailing text after the digits): the lookups
	// that used it before keep accepting the same ids. GameFormRef.h looks the form up.
	inline std::optional<FormRef> ParseFormRef(const std::string& a_ref)
	{
		const auto bar = a_ref.find('|');
		if (bar == std::string::npos) return std::nullopt;
		try {
			return FormRef{ a_ref.substr(0, bar), static_cast<std::uint32_t>(std::stoul(a_ref.substr(bar + 1), nullptr, 16)) };
		} catch (...) {
			return std::nullopt;
		}
	}
}
