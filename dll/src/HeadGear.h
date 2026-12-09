#pragma once
#include <cstdint>

namespace OSV::HeadGear
{
	// biped slots 30, 31, 42, 43, 44, 55 (view/js/clothes.js PARTS.head)
	constexpr std::uint32_t kHeadSlots = 0x00000001u | 0x00000002u | 0x00001000u | 0x00002000u | 0x00004000u | 0x02000000u;
	constexpr std::uint32_t kHairSlot = 0x00000002u;   // slot 31

	// OStim's own undressing skips what its undressing slot mask leaves out (default 0x3D8BC39D has no slot 31 and no 42,
	// so a helmet on 31 + 42 stays on) and anything with the NoStrip keyword. OStim VN takes a worn head-slot item itself
	// when the story asked for it. An armor that only sits on slot 31 is a wig / hair piece: left alone.

	// does an `undress` of a_requested (0 = everything) reach the head slots?
	constexpr bool Reaches(std::uint32_t a_requested) { return a_requested == 0 || (a_requested & kHeadSlots) != 0; }

	// should this worn armor (a_slots = its biped mask) come off for that request?
	constexpr bool Takes(std::uint32_t a_requested, std::uint32_t a_slots, bool a_noStrip)
	{
		const std::uint32_t want = a_requested == 0 ? kHeadSlots : (a_requested & kHeadSlots);
		const std::uint32_t head = a_slots & kHeadSlots;
		return !a_noStrip && head != 0 && head != kHairSlot && (head & want) != 0;
	}

	static_assert(Reaches(0) && Reaches(0x4u | kHeadSlots) && !Reaches(0x4u));
	static_assert(Takes(0, 0x2u | 0x1000u, false));       // helmet on 31 + 42
	static_assert(!Takes(0, 0x2u, false));                // a wig
	static_assert(!Takes(0, 0x1u, true));                 // NoStrip
	static_assert(!Takes(0x4u, 0x1u, false));             // body only was asked
	static_assert(Takes(0x1000u, 0x2u | 0x1000u, false)); // circlet slot asked
}
