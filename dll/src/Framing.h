#pragma once

namespace OSV
{
	// The story page's framing check (Framing.cpp): when a choice prompt, the end panel or an effect beat is on the page,
	// the view should show the actors. A transition clip is checked too: a bad first look is only logged, a bad second look a
	// few seconds later is acted on. So is the first page after a join or swap (Joined). A moment after such a page
	// shows, the rendered camera is checked (FrameCheck.h: every partner's face in frame, the player in frame, the camera
	// not inside a body, no face covered: line tests plus the rendered frame's depth at each face, Depth.h, when it reads).
	// When it shows nothing:
	//  - Cinematic OStim Camera is filming: it is asked for a new shot (Camera::CutNow) when its build can be, and that shot
	//    is checked once more about a second later (at most 2 asks a page); still bad, or no CutNow in its build: it is
	//    stopped, OStim VN's story shot (below) takes the view across pages, and COC films again (CinematicOStimCamera.Start)
	//    as soon as OStim's scene moves to another node. The T playtest: COC filmed a painting, vials or the floor of a
	//    bath for whole stories and nothing happened.
	//  While COC is installed, every page (not only those above) is also watched every few seconds for COC's later cuts
	//  (its own clock, 6-12 s a shot): two bad checks in a row act as above. A face under the text box (the bottom
	//  quarter of the screen) counts as out of frame.
	//  - else OStim VN's story shot for that page: the free camera at a spot with a clear view of every face, its distance
	//    and aim fitted so every head and hip sits in frame above the text (FrameCheck::FitShot). Up to 5 spots are looked
	//    at on screen; when none is good the view goes back to the one that showed the most (FrameCheck::ShowScore).
	// Never: a POV the camera selector picked, Improved Camera's first person, a watch story's camera, a camera the
	// player turned by hand in the last seconds. Every decision goes to the log ("camera: framing: ..."). Game thread.
	namespace Framing
	{
		void Init();                                                           // kDataLoaded: the hand-input sink
		void Page(std::uint64_t a_epoch, int a_visit, const std::string& a_beat, const std::string& a_why);   // op "frame"
		void Release(const char* a_why);                                       // the page moved on: our shot ends, COC back
		void Tick();                                                           // each poll tick of the story's scene
		void SceneEnd();                                                       // the scene ended or a game loads
		void SceneMoved(const std::string& a_sceneId);                         // OStim's scene node now: a shot in place of COC's ends
		void Joined();                                                         // the player's scene came from a join or swap: its first page is checked
		// the rendered camera judged on a_actors as a page is (FrameCheck.h, with the depth buffer when it reads): a_then(true)
		// when it shows them, with the verdict and what each actor shows, and how much of them it shows (FrameCheck::ShowScore,
		// to keep the best of bad shots); a frame or two later (the depth read), game thread. The seat's own shot checks
		// itself with it (Camera.cpp). Every head and hip must be in frame above the text box (FrameCheck::Judge's Cropped).
		void OnScreen(const std::vector<RE::Actor*>& a_actors, std::function<void(bool, std::string, int)> a_then);
		// how many of a_actors' faces a camera at a_at would see: a clear line to the head and no other actor's head, shoulders
		// or torso in front of the face (the forecast the story shot ranks its spots by)
		int FacesClearFrom(const RE::NiPoint3& a_at, const std::vector<RE::Actor*>& a_actors);
		// the tangents of half the rendered camera's horizontal and vertical view (for FrameCheck::FitShot)
		std::pair<float, float> ViewTan();
		// the partners of the player's last story scene (kept past its end, for the placement after it)
		std::vector<RE::ActorHandle> LastPartners();
	}

	// After the player's story scene ends (EndPlacement.cpp): when the player is left standing inside another actor or
	// facing a wall within a step, they are moved to the nearest free spot on the navmesh (or, without one, a spot the
	// rays find: floor under it, no wall between, no furniture, no actor) and turned to face the partner. Checked a moment
	// after the end and again after a teleport (a destination's return trip) for half a minute, until the player moves.
	namespace EndPlacement
	{
		void AfterScene(std::vector<RE::ActorHandle> a_partners, std::function<bool()> a_isStillIdle);
		void Cancel();   // a new scene or a load
	}
}
