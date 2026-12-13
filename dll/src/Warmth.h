#pragma once

namespace OSV
{
	// Survival mods: the player doesn't get colder while OStim VN's scene runs (Warmth.cpp, SceneWarmth). Game thread.
	namespace Warmth
	{
		void Begin();   // OStim VN's scene started (a story or a watch)
		void Tick();    // each poll tick of the scene
		void End();     // the scene ended or a game loads
	}
}
