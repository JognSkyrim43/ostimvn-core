#pragma once

namespace OSV
{
	// The scene's view (Pov.cpp; docs/player-guide.md "Camera"): the page's camera selector and the head hiding.
	//  - "cinematic": whatever films the scene (Cinematic OStim Camera, OStim's camera, Improved Camera). The default.
	//  - an actor's form id (8 hex digits): a first-person view from that actor's head, with that actor's own head, hair
	//    and headgear hidden. The free camera sits at the eyes every frame; it looks at the nearest partner's face and the
	//    contact area, smoothed (setting PovFocus, PovAim.h), else where the head faces. The mouse adds an offset that
	//    eases back. The same view pressed again, or a new scene, chooses the partner again.
	//    Cinematic OStim Camera, when it films the scene, is paused for it and gets the scene back after.
	//  - Improved Camera's first person while the overlay shows: the player's head, hair and headgear are hidden, so the
	//    camera isn't inside them (setting HideHeadFirstPerson, on by default). Only while that is the rendered view:
	//    any other camera (free camera, POV, another state) shows the head again at once (PovHead.h).
	// Every change is put back exactly: only what was hidden here is shown again. Game thread only.
	namespace Pov
	{
		void Init();   // kDataLoaded: the camera states' Update hooks
		// the views the page offers for these actors (the running player scene's): [{ id, name, creature }], the first
		// one "cinematic". An actor without a usable head bone is left out.
		json Options(const std::vector<RE::Actor*>& a_actors);
		std::string Current();   // "cinematic" or the actor's form id
		bool Set(const std::string& a_view, const std::vector<RE::Actor*>& a_actors, std::string& a_err);
		void Tick(bool a_playerScene);   // each poll of the player's scene: the head hiding's conditions, the POV's actor still there
		void SceneEnd();                 // the scene ended or a game loads: everything back
	}
}
