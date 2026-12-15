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
		std::string WatchState();              // "none" | "cinematic" | "ostim" | "shoulder" | "front": what films the watch now (logs, the dev tests)

		// A seated watch (SceneSeat.cpp): the player sits in their own OStim thread (0) beside the NPC thread.
		//  - Cinematic OStim Camera installed and WatchCamera auto / cinematic: COC films the seated watch; OStim VN never
		//    switches it off. SeatClaim takes COC's scene for "OStimVN" before the seat starts, so COC's own script leaves
		//    the seat alone (it claims "OStim" first, and fails). A claim that is held also stops COC's watching (its
		//    PlayerSceneOn counts any owner), so focus main lets it go once the seat runs (COC's script has had its start
		//    event by then) and films the NPC thread through the watch path (WatchToggle / WatchedScene), as an unseated
		//    watch. Focus seat hands the player's scene to COC as COC's own script starts one (ClaimScene,
		//    SetSceneSource, SceneStarted).
		//  - Without COC, or WatchCamera ostim / off (or COC's watch didn't start after its tries): main = a free-camera
		//    shot of the NPCs from near the seated player; seat = a front shot of the player. The claim holds while seated.
		//    Set once on each switch; the view before goes back when the watch ends.
		void SeatClaim(std::function<void(bool)> a_done);   // a_done(true): held, or nothing to claim
		void SeatFocus(std::uint32_t a_watchThread, bool a_seat, const std::string& a_seatScene);
		void SeatEnd(bool a_release);           // the seat ends: a claim we hold goes back (not after a load: COC forgot it)
		void Init();                           // kDataLoaded: the ostim_furniturechanged sink
		void Tick(std::uint32_t a_thread);     // each poll tick of the player's scene (game thread): read the camera
		void SceneEnd();                       // the scene ended or a game loads
		// OStim VN's scene is at this scene now (its start, each node change; game thread): a move to another pose class
		// asks Cinematic OStim Camera for a new shot a moment later (CameraReframe)
		void PoseChanged(std::uint32_t a_thread, const std::string& a_sceneId);
		// asks Cinematic OStim Camera for a new shot now; false without it or in a build with no CutNow (game thread).
		// a_from: who asks, for the log
		bool CutNow(std::string a_from);
		// the player's own story scene ended (not a watch): when a free camera is still on a moment later (OStim's end
		// turns its own off; a camera mod's can stay, aimed at a wall while the page's last line lingers), turn it off
		// so the player's normal camera is back. a_isStillIdle: no new scene meanwhile.
		void AfterPlayerSceneEnd(std::function<bool()> a_isStillIdle);

		// A beat's `positions` restarts the player's thread: OStim NG has no way to reorder the actors of a running thread,
		// its MigrateThread stops the thread and starts a new one (Scene::Positions). Cinematic OStim Camera's key script
		// (COC_KeyAlias) ends its filming on OStim's ostim_end, so each swap handed the view back for about half a second
		// and filmed the new thread from a fresh starting shot (the B9 playtest: four times in one story).
		// HoldSceneEnd unregisters that script from ostim_end / ostim_totalend for the migration; the new thread's
		// ostim_start then reaches COC as the same scene reported again (same partner), and it films on. COC is never
		// stopped or replaced. a_then(held) runs on the game thread; at once with false when there is nothing to hold
		// (no COC, another COC build whose key script differs).
		void HoldSceneEnd(std::function<void(bool)> a_then);
		// The migration is over: COC's script hears ends again. a_sceneGone: the player's scene really ended while the end
		// was held (a failed migration, a stop), so COC is told what its script would have done (SceneEndedBy "OStim").
		// a_loading: a game loads, and COC's script registers again by itself (OnPlayerLoadGame).
		void ReleaseSceneEnd(bool a_sceneGone, bool a_loading = false);
	}
}
