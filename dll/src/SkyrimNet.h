#pragma once

namespace OSV
{
	// SkyrimNet (optional, SkyrimNet.cpp): a finished story run sends each NPC of its cast a memory of it
	// (SkyrimNetApi.RegisterPersistentEvent, called by name through the VM). Game thread.
	namespace SkyrimNet
	{
		struct Ending
		{
			std::string script, run, beat;   // the script that played (a version's own id), its run, the end beat ("" when cut short)
			std::uint64_t epoch = 0;
			bool completed = false;          // reached an end beat
			bool failed = false;             // the story could not play here (no memory)
			std::vector<RE::Actor*> cast;    // the thread's actors in OStim's order (the player too)
			std::map<std::string, RE::Actor*> roles;
		};
		void Init();      // kDataLoaded: look for SkyrimNet (one log line)
		bool Present();   // SkyrimNet.dll and its SkyrimNetApi script (checked once, cached)
		void StoryFinished(const Ending& a_end);
	}
}
