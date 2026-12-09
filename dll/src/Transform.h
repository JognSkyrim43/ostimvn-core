#pragma once

namespace OSV
{
	// A quest start's Transform effect (Transform.cpp, docs/quests.md): an actor turns into another form with a race
	// change (Farkas into a werewolf), remembered in the co-save, and turns back after their next story, on a Turn back
	// effect, or on load when the save was made during that story. Game thread, except the serialization callbacks.
	namespace Transform
	{
		// a_into: "werewolf" or "<plugin>|<race id>"; a_requires: { quests, globals, property }. false + a_why when refused
		bool Turn(RE::Actor* a_actor, const std::string& a_into, bool a_back, const json& a_requires, std::string& a_why);
		// Turn once the actor is out of their OStim scene (a story's end comes while its scene closes); tells the player
		// when it is refused
		void TurnSoon(RE::ActorHandle a_actor, const std::string& a_into, bool a_back, const json& a_requires);
		bool TurnBack(RE::Actor* a_actor, const char* a_why);   // false when the actor isn't in another form
		void StoryStarted(RE::Actor* a_actor);                  // a story with the actor starts (a turn back may wait for its end)
		void StoryEnded(RE::Actor* a_actor);                    // it ended (any way): turn back when that was asked
		bool IsTurned(RE::Actor* a_actor);
		void Register();                                        // kDataLoaded: TESSwitchRaceCompleteEvent
		void OnPreLoad();                                       // invalidate delayed transformations in the old game
		void OnGameLoaded();                                    // restore actors saved before the switch or during a story that turns them back
		void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
		void Load(SKSE::SerializationInterface* a_intfc);       // the record's data (CoSave.cpp reads the record header)
		void Revert();
	}
}
