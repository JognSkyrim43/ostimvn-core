#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>

// A guard for a game crash on loading a save (playtest AB, 2026-12-15): see LoadGuard.cpp.
namespace OSV::LoadGuard
{
	// kDataLoaded, after every plugin's forms are in: build the table, then hook (Skyrim 1.6.1170 only).
	void Install();
	// kPostLoadGame / kNewGame: log how many reads the guard caught since the last report (one line, main thread).
	void Report();

	// Skyrim 1.6.1170's cell far clip, Address Library ID 18952 (exe+0x2B6860), all 0x2F bytes as read from the game's
	// code (-1: the jne's rel32, any value). An interior cell (flag 1) whose lighting data inherits the far clip from its
	// template (0x80) loads the template (cell+0x138) into rcx and jumps (jne at +0x1F) to the template's far-clip read.
	inline constexpr std::size_t kFarClipJne = 0x1F;   // 0F 85 rel32
	inline constexpr std::array<std::int16_t, 0x2F> kCellFarClip{
		0xF6, 0x41, 0x40, 0x01,                     // test byte ptr [rcx+40h], 1
		0x74, 0x25,                                 // je  -> return 0
		0x48, 0x8B, 0x41, 0x68,                     // mov rax, [rcx+68h]      the cell's lighting data
		0x48, 0x85, 0xC0,                           // test rax, rax
		0x74, 0x1C,                                 // je  -> return 0
		0xF6, 0x40, 0x58, 0x80,                     // test byte ptr [rax+58h], 80h   inherit the far clip
		0x74, 0x10,                                 // je  -> the cell's own far clip
		0x48, 0x8B, 0x89, 0x38, 0x01, 0x00, 0x00,   // mov rcx, [rcx+138h]     the lighting template
		0x48, 0x85, 0xC9,                           // test rcx, rcx
		0x0F, 0x85, -1, -1, -1, -1,                 // jne the template's far-clip read
		0xF3, 0x0F, 0x10, 0x40, 0x20,               // movss xmm0, [rax+20h]
		0xC3,                                       // ret
		0x0F, 0x57, 0xC0,                           // xorps xmm0, xmm0
		0xC3,                                       // ret
	};
	// the jne's target (exe+0x290130, no Address Library ID of its own; crash logs name it 18301+0x20): the crash site
	inline constexpr std::array<std::uint8_t, 6> kTemplateFarClip{ 0xF3, 0x0F, 0x10, 0x41, 0x40, 0xC3 };   // movss xmm0, [rcx+40h]; ret

	// a_fn: the bytes of the cell's far clip at a_fnAddr. The jne's target when they match kCellFarClip, else nothing.
	inline std::optional<std::uintptr_t> FarClipJumpTarget(const std::uint8_t* a_fn, std::uintptr_t a_fnAddr)
	{
		for (std::size_t i = 0; i < kCellFarClip.size(); ++i)
			if (kCellFarClip[i] >= 0 && a_fn[i] != static_cast<std::uint8_t>(kCellFarClip[i])) return std::nullopt;
		std::int32_t rel = 0;
		std::memcpy(&rel, a_fn + kFarClipJne + 2, sizeof(rel));
		return a_fnAddr + kFarClipJne + 6 + static_cast<std::intptr_t>(rel);   // rel32 counts from the end of the 6-byte jne
	}
}
