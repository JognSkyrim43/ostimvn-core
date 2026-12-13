#pragma once

namespace OSV
{
	// A small marker above NPCs who offer a [VN] start topic now (GiverMarkers.cpp, QuestGiverMarkers).
	namespace GiverMarkers
	{
		void Start();   // kDataLoaded: the 1.5 s check on the game thread
		void Reset();   // kPreLoadGame
	}
}
