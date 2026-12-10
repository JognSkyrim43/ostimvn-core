#pragma once

namespace OSV
{
	// The player's camera across OStim's furniture moves (Camera.cpp): OStim's ChangeFurniture restarts its scene camera,
	// which drops the third-person zoom to the player's head; the view before the move is put back for a few seconds.
	namespace Camera
	{
		// Watch stories (the thread holds only NPCs): OStim's scene camera, the cinematic camera and the player's scene
		// UI belong to player threads, so OStim VN gives the NPC thread the same camera. All on the game thread.
		//  - Cinematic OStim Camera installed (and WatchCamera auto / cinematic): its own Watch path, the one the Watch key
		//    uses (CinematicOStimCamera.WatchToggle), checked with WatchedScene until it films this thread.
		//  - else OStim's own scene mode, as its Thread does for the player (Improved Camera's forced third person, or its
		//    free camera when OStim's MCM says so, its FOV), put back by WatchEnd.
		void WatchBegin(std::uint32_t a_thread);
		// Join restores the watch camera before migration. PlayerScene hands off to a scene that already owns the camera.
		enum class WatchExit { Restore, Join, PlayerScene };
		void WatchEnd(const char* a_why, WatchExit a_exit = WatchExit::Restore);
		void RestoreHandedOffSettings();       // after the incoming player scene releases the camera, even with no overlay
		void RestoreAfterPlayerScene(std::function<bool()> a_isStillIdle);   // give a migrating player thread time to restart
		// the player's scene started after a join: when the cinematic camera filmed the watch, it films this one too
		void AfterJoin(RE::Actor* a_partner);
		std::string WatchState();              // "none" | "cinematic" | "ostim": what films the watch now (logs, the dev tests)
		void Init();                           // kDataLoaded: the ostim_furniturechanged sink
		void Tick(std::uint32_t a_thread);     // each poll tick of the player's scene (game thread): read the camera
		void SceneEnd();                       // the scene ended or a game loads
		// the player's own story scene ended (not a watch): when a free camera is still on a moment later (OStim's end
		// turns its own off; a camera mod's can stay, aimed at a wall while the page's last line lingers), turn it off
		// so the player's normal camera is back. a_isStillIdle: no new scene meanwhile.
		void AfterPlayerSceneEnd(std::function<bool()> a_isStillIdle);
	}
}
