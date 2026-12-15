#pragma once

// A guard for a game crash on loading a save (playtest AB, 2026-12-15): see LoadGuard.cpp.
namespace OSV::LoadGuard
{
	// kDataLoaded, after every plugin's forms are in: build the table, then hook (Skyrim 1.6.1170 only).
	void Install();
	// kPostLoadGame / kNewGame: log how many reads the guard caught since the last report (one line, main thread).
	void Report();
}
