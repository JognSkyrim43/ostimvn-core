#pragma once

#include "PoseClass.h"

namespace OSV
{
	// OStim's scene files (Scenes.cpp): GET /api/scenes. Read once (Preload's thread, or the first All()), cached; thread-safe.
	namespace Scenes
	{
		json All();     // [{ id, name, pack, actors: [{ intendedSex, type }], navigations, destination, furniture, length, speeds }]; blocks until read
		void Preload(std::function<void()> a_done);   // read them on a background thread; a_done runs there afterwards
		bool Ready();   // read (All() returns at once)
		// the scene's moves from the scene files: [{ sceneId, dest, label, transition }], as OStim's navigation list gives them for a
		// player thread. A watch thread's own list is the player UI's (OStim NG ModAPI GetNavigationOptions), so the page uses this.
		json Moves(const std::string& a_sceneId);
		bool IsTransition(const std::string& a_sceneId);
		// the scene's slot types (lower case, "npc" by default) in slot order; nullopt until read, or for a scene without a file
		std::optional<std::vector<std::string>> SlotTypes(const std::string& a_sceneId);
		// the scene's slot sexes ('M', 'F', '*' any) in slot order; nullopt until read, or for a scene without a file
		std::optional<std::vector<char>> SlotSexes(const std::string& a_sceneId);
		bool FitsSceneActors(const std::string& a_sceneId, const std::vector<RE::Actor*>& a_actors,
			bool a_checkSex, bool a_checkRequirements);
		// a scene's slots as OStim checks actors against them (a refusal's detail): type, intended sex ('M', 'F', '*') and the
		// actor requirements (the slot's own and its actions'), sorted; nullopt until read, or for a scene without a file
		struct SlotNeeds
		{
			std::string              type;
			char                     sex = '*';
			std::vector<std::string> requirements;
		};
		std::optional<std::vector<SlotNeeds>> SlotNeedsOf(const std::string& a_sceneId);
		// is a_requirement in the actor's requirement set (OStim's ActorPropertyTable::getActorRequirements, mirrored from
		// its "actor properties" files)? nullopt when the DLL can't tell: OStim puts the actor in its schlongified faction
		// while it checks, and a perk that tests that faction (OStim.esp's OStimSchlongifiedCondition) decided it. Game thread
		std::optional<bool> ActorMeets(RE::Actor* a_actor, const std::string& a_requirement);
		// the kind of pose the scene films as (PoseClass.h); Unknown until read, for an unknown id or a scene without pose tags
		PoseClass::Pose PoseOf(const std::string& a_sceneId);
		// the scene's furniture type in lower case ("" = none, "bed", ...); nullopt until the files are read or for an unknown id
		std::optional<std::string> FurnitureOf(const std::string& a_sceneId);
		// OStim's FurnitureType::isChildOf: a_type is a_of or one of its subtypes ("" = "none"; "bed" is a child of "none")
		bool FurnitureChildOf(std::string a_type, const std::string& a_of);

		// OStim's actor types (docs/versions.md section 3), from its "actor properties" files: read once (PreloadActorTypes
		// at kDataLoaded, on a background thread; or the first caller). GET /api/actor-types.
		void        PreloadActorTypes();
		json        ActorTypes();                  // the distinct types, lower case, sorted, "npc" always included. Any thread
		// the actor's type as OStim gives it (ActorPropertyTable::getActorType): the highest-level entry whose perk
		// conditions are true on the actor; "" when none ("npc" by the ActorTypeNPC keyword if no file gives "npc"). Game thread
		std::string ActorType(RE::Actor* a_actor);
	}
}
