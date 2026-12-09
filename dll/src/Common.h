#pragma once

namespace OSV
{
	// The API version for story packs and Papyrus (docs/api.md section 1): an integer that grows only when the script
	// format, the Papyrus API or the ModEvents gain something packs depend on. Never reused or lowered. A pack.json
	// "api" above it turns the pack off (PackLoader.cpp). Papyrus GetApiVersion(), /api/info "api", the load log line.
	inline constexpr int kApiVersion = 3;

	// Bumps when a save starts loading or a new game starts (main.cpp, before any other kPreLoadGame work). A start
	// request, a readiness snapshot, a remembered cast pick or a delayed task made under an older value belongs to the
	// game that was left: it is dropped, never applied to the loaded one. Any thread.
	inline std::atomic<std::uint64_t> g_loadGeneration{ 1 };
	inline std::uint64_t LoadGeneration() { return g_loadGeneration.load(); }
}
