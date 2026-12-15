#pragma once

// OSV::Scene inside: the running thread's state and what Scene, SceneActors, SceneNavigate, SceneStart and
// SceneWatch.cpp share. The API is Scene.h.
#include "Common.h"
#include "Settings.h"
#include "View.h"
#include "Camera.h"
#include "SkyrimNet.h"
#include "Bystanders.h"
#include "Scene.h"
#include "ReviewNotes.h"
#include "Scripts.h"
#include "Quests.h"
#include "Characters.h"
#include "Scenes.h"
#include "Web.h"
#include "GameFormRef.h"
#include "Text.h"
#include "StoryFail.h"
#include "HeadGear.h"
#include "SceneEnd.h"
#include "StartGuard.h"
#include "SceneFallback.h"
#include "IdIndex.h"
#include "OverlayLanguage.h"

#include "Climax.h"
#include "ToyGuard.h"
#include "ReplayCast.h"
#include "ReplayRules.h"
#include "StoryLifetime.h"
#include "StoryEquips.h"
#include "OStimVN_OStimAPI.h"

#ifdef GetObject
#	undef GetObject   // Windows names GetObject as GetObjectW in a Unicode build.
#endif

namespace OSV::Scene
{
	namespace detail
	{
		namespace TA = OStimAPI::Thread;
		namespace SA = OStimAPI::Scene;

		constexpr const char* kPlugin = "OStimVN";
		constexpr int         kEndLingerMs = 4000;   // the page stays up this long after the scene ends
		constexpr int         kWatchClimaxEndS = 15;  // a watch thread ending this soon after a scripted climax: OStim's end-on-climax
		constexpr const char* kMetaRun = "osv:run=";

		inline TA::IThreadInterface* g_thread = nullptr;
		inline SA::ISceneInterface*  g_scene = nullptr;
		inline std::atomic<bool>     g_active{ false };
		inline std::atomic<std::uint32_t> g_threadId{ 0 };
		inline std::atomic<std::uint64_t> g_epoch{ 0 };   // bumps on every start / end, so a stale poller stops
		inline std::uint64_t         g_climaxThread = 0;    // generation from OStim's player-thread start callback
		inline std::string           g_lastSent;            // last state JSON sent (game thread only)
		inline std::string           g_test;                // the running thread is this dev test ("" = none; game thread only)
		inline std::string           g_script;              // the script the page plays in the running thread ("" = none; game thread only)
		inline StoryLifetime         g_storyLifetime;
		inline std::vector<RE::ActorHandle> g_replayCast;     // the completed run's actors in OStim slot order
		inline bool                  g_replaying = false;
		inline bool                  g_replayEndSent = false;   // OSV_ReplayEnd went out for this replay (once)
		inline ReplayRules::FlagOverlay g_replayFlags;          // the replay's own story flags; dropped at its start, end and stop
		inline json                  g_offers = json::array();   // scripts with trigger "manual" the player may start (game thread only)
		inline std::uint64_t         g_startSeq = 0;        // bumps on every start / end event: a late metadata answer for an old one is dropped
		// Persistent OActor overrides that OStim's migration snapshot omits, keyed by actor and setting.
		inline std::map<std::pair<RE::FormID, std::string>, json> g_overrides;
		struct PartialClothes { std::uint32_t off = 0, on = 0; };
		inline std::map<RE::FormID, PartialClothes> g_partialClothes;
		// the playing story's equip objects still on, per actor: put back after a positions migration (StoryEquips.h)
		inline StoryEquips::Ledger   g_equips;
		inline bool                  g_owned = false;       // the running player thread was started through OStim VN
		inline std::map<std::string, std::uint32_t> g_roles;          // the cast bound to the thread's actors: role -> FormID (state.roles)
		// watch stories: the thread holds only NPCs and the player watches (BindWatch, docs/api.md section 12)
		inline bool                  g_watch = false;       // the running thread is a watch thread (game thread only)
		inline std::atomic<std::uint32_t> g_watchThread{ 0 };   // its id for the mod-event sink (any thread); 0 = none
		inline std::string           g_watchRun;            // its osv:run id
		inline std::string           g_watchScene;          // NPC thread's node, from OThread.GetScene and scenechanged events
		inline std::uint64_t         g_watchNodeRevision = 0;
		inline bool                  g_watchReadPending = false;
		inline std::string           g_watchEndBeat;        // the page is on this end beat of the watch story ("" = not on one)
		inline RE::FormID            g_watchCell = 0;
		inline RE::NiPoint3          g_watchCenter;
		inline json                  g_watchFinale;        // last live state if the installed OStim can end the watch on climax
		inline bool                  g_watchReading = false;
		// the last scripted climax of the watch story: OStim without the climax guard ends the NPC thread ~4 s after it
		inline std::optional<std::chrono::steady_clock::time_point> g_watchClimaxAt;
		struct WatchActorPose
		{
			RE::FormID actor;
			RE::FormID cell;
			RE::NiPoint3 before;
			RE::NiPoint3 angle;
			RE::NiPoint3 inScene;
		};
		// OStimVN.Start's request for the next player thread. SetPendingScript writes it on a Papyrus VM thread; Decide,
		// the watch bind, the join and the load reset use it on the game thread. Every access holds g_requestLock
		// briefly and calls nothing out while it holds it (copy out, then act).
		struct PendingRequest
		{
			std::string   script;       // OStimVN.Start asked OStim to play this script
			std::string   run;          // the request's ID ("" = no pending request)
			std::string   questRun;     // request made just before the builder starts
			std::uint64_t generation = 0;   // the load generation of the request (a run of a left game never binds)
			std::chrono::steady_clock::time_point since{};   // when SetPendingScript made it (OStimVN.ThreadState)
			std::map<std::string, std::uint32_t> roles;   // the cast as OStimVN.StartScript bound it (Scripts::LastPick)
			std::vector<std::uint32_t>           actors;  // ... and the actors it ordered
			std::string   start;        // the scene the script starts in (a warning when OStim drops it)
			RE::FormID    watchCell = 0;
			std::vector<WatchActorPose> watchPoses;
			// a swap's next story (SceneSwap.cpp): this cast role is the actor who left for the seat, bound by FormID
			std::string   seatRole;
			RE::FormID    seatActor = 0;
		};
		inline std::mutex            g_requestLock;
		inline PendingRequest        g_request;             // guarded by g_requestLock
		PendingRequest PendingCopy();
		// OStimVN.ThreadState (VM threads) while a beat migrates the story's thread (Positions): the thread being rebuilt
		// (-1 none) and since when, in steady-clock ms. Set before MigrateThread, cleared when its callback runs here.
		inline std::atomic<std::int32_t> g_rebuildThread{ -1 };
		inline std::atomic<long long>    g_rebuildSinceMs{ 0 };
		inline std::vector<WatchActorPose> g_watchPoses;
		inline std::vector<WatchActorPose> g_loadedWatchPoses;
		struct JoinState { bool on = false; std::string run; std::uint64_t epoch = 0; };
		inline JoinState             g_join;                // a join is under way: the player's thread that starts next carries the next story
		inline OStimAPI::Plugin::ThreadInterface* g_threads = nullptr;   // OStim's plugin interface "Threads" (setStartingNodeSafe), or null
		std::map<std::string, std::uint32_t> FormIds(const std::map<std::string, RE::Actor*>& a_roles);
		std::vector<RE::ActorHandle> ActorHandles(const std::vector<RE::Actor*>& a_actors);
		std::string Str(const char* a_s);
		RE::FormID CellId(const RE::TESObjectREFR* a_ref);
		std::vector<WatchActorPose> CaptureWatchPoses(RE::FormID a_cell);
		void ReportFailedStart(const std::string& a_script, const std::string& a_run, const std::string& a_questRun);
		std::string CurrentScene(std::uint32_t a_id);
		void SelectStory(const std::string& a_script, std::string a_run = {});
		std::string ActorName(std::uint32_t a_formID);

		using Text::Lower;

		class StringCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit StringCallback(std::function<void(bool, std::string)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(RE::BSScript::Variable a_result) override
			{
				const bool  ok = a_result.IsString();
				std::string s = ok ? std::string(a_result.GetString()) : std::string();
				SKSE::GetTaskInterface()->AddTask([then = _then, ok, s = std::move(s)]() { then(ok, s); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(bool, std::string)> _then;
		};
		void ReadWatchScene(std::uint32_t a_id, std::function<void(bool, std::string)> a_then);

		class FurnitureCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit FurnitureCallback(std::function<void(bool, std::string)> a_done) :
				_done(std::move(a_done)) {}

			void operator()(RE::BSScript::Variable a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([done = _done, value = std::move(a_result)]() {
					if (value.IsNoneObject() || (value.IsObject() && !value.GetObject()))
						return done(true, {});   // OStim has no furniture reference
					const auto furniture = value.IsObject() ? value.Unpack<RE::TESObjectREFR*>() : nullptr;
					const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
					if (!furniture || !vm) return done(false, {});
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new StringCallback(done) };
					const auto args = RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(furniture));
					if (!vm->DispatchStaticCall("OFurniture", "GetFurnitureType", args, cb)) done(false, {});
				});
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(bool, std::string)> _done;
		};

		// Round G2 diagnostics (heap corruption in OStim's expression maps at a scene's close): OActor.Climax and
		// PlayExpression / ClearExpression run on a Papyrus VM thread, outside OStim's own loop. Each dispatch gets a
		// number; the log line of the dispatch (time, game thread id, OStim thread, node) and of its return (time, the
		// thread that finished the call, delay) carry it. Logging only: what the calls do is unchanged.
		inline std::atomic<std::uint64_t> g_actorCallSeq{ 0 };

		class ActorCallLog : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			ActorCallLog(std::uint64_t a_seq, std::string a_what) :
				_seq(a_seq), _what(std::move(a_what)), _sent(std::chrono::steady_clock::now()) {}
			void operator()(RE::BSScript::Variable) override
			{
				// on the VM thread that ran the native, right after it returned (the log line's own thread id says which)
				const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - _sent).count();
				logger::info("actors: #{} {} ran and returned, {} ms after the dispatch", _seq, _what, ms);
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::uint64_t _seq;
			std::string _what;
			std::chrono::steady_clock::time_point _sent;
		};
		std::string MissingPropPlugin(const std::string& a_scene);
		void Decide(std::uint32_t a_id, bool a_metaOk, const std::vector<std::string>& a_meta, std::string a_watchScene = {});
		void FinishStory(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat, bool a_completed, bool a_failed = false, bool a_joining = false);
		void ClearWatch();
		void Notify(const std::string& a_text);
		void TeardownWatch(const char* a_why, bool a_completed, bool a_release, bool a_linger = true);
		void AbandonWatch(const char* a_why);
		void WatchThreadEnded(const char* a_why);
		void WatchNode(std::string a_scene);
		void WatchTick();
		bool Ready(std::string& a_err);
		void RestoreHeadGearAfterEnd();
		void ForgetHeadGear();

		// the chain step under way: the next story waits for the thread to arrive in `wait` on the new furniture
		struct ChainStep
		{
			std::uint64_t seq = 0;      // bumps on every step, end and load: a late answer for an old one is dropped
			std::string   story;        // the next story (its version is picked again on arrival)
			std::string   run;
			std::string   fallback;     // played where they are when no furniture is near
			std::string   wait;         // the scene the thread moves to ("" = not waiting; "*" = any next scene)
			std::uint32_t thread = 0;
		};
		inline ChainStep g_chain;
		void ChainClear();
		void ChainOnNode();

		// ---- the player's seat in a watch story (SceneSeat.cpp; docs/api.md section 12, "Seat and focus")
		// The seat is the player's own OStim thread (0): the player alone on a chair or a bench near the watch cast. Game
		// thread only.
		enum class SeatPhase { None, Search, Claim, Pending, Bound, Closing };
		struct SeatState
		{
			SeatPhase     phase = SeatPhase::None;
			std::uint64_t seq = 0;          // bumps on every begin and end: a late answer for an old seat is dropped
			std::uint64_t epoch = 0;        // the watch's g_epoch
			std::uint32_t watchThread = 0;
			std::string   run;              // the watch's run: the seat's metadata is osv:seat:<run>
			json          setup;            // the story's setup.seat
			std::string   furniture;        // the type found: "chair" or "bench"
			RE::ObjectRefHandle chair;
			std::string   scene;            // the seat's scene now (OStim's spelling)
			std::string   focus = "main";   // what the camera shows: "main" (the NPCs) or "seat" (the player)
			std::string   closeWhy;
			std::optional<int> pendingSpeed;   // a beat's speed that waits for its own scene change (the seat's next node)
			std::chrono::steady_clock::time_point startAt;
			// a seat that was cancelled while OStim was starting it: its start is ours and is stopped, never taken for
			// another mod's scene (it would end the watch)
			std::optional<std::chrono::steady_clock::time_point> lateUntil;
		};
		inline SeatState g_seat;
		bool SeatBegin(std::uint32_t a_watchThread);   // after the watch binds: true when the story has a player seat (it starts the camera then)
		bool SeatExpects(std::uint32_t a_id);           // a player thread start may be our seat (it is classified by its metadata)
		void SeatStarting(std::uint64_t a_boundary);     // ... the climax guard follows its generation before the metadata comes
		bool SeatStarted(std::uint32_t a_id, bool a_metaOk, const std::vector<std::string>& a_meta);   // true: it was ours (bound or stopped)
		bool SeatEnded(std::uint32_t a_id, std::uint64_t a_boundary);   // true: thread 0 was our seat
		bool SeatNode(std::uint32_t a_id);               // true: a node change of our seat (the page gets the state; no chain step)
		bool SeatHolds(std::uint32_t a_id);              // thread a_id is our seat (running, starting or closing)
		bool SeatTeardown(const char* a_why);            // the watch ends: the seat stops. True when thread 0 was our seat
		void SeatStand(const char* a_why, std::function<void(bool)> a_then);   // the player gets up (a join), then a_then
		void SeatTick();                                 // each watch poll: a fight ends the watch (seated or not)
		void SeatReset();                                // a game loads: OStim closes the threads; nothing is called
		json SeatJson();                                 // state.seat for the page
		// shared with SceneSwap.cpp: a seat scene (an id or {M, F}) for a sex; undress / dress an actor (OActor)
		std::string PickSeatScene(const json& a_scene, char a_sex);
		// a conjured chair (SeatChair.cpp, setup.seat.summon): placed between the player and the cast; released once
		// nobody sits on it any more (the seat, then a swap's leaver)
		RE::TESObjectREFR* SummonSeatChair(RE::TESObjectREFR* a_center);
		bool IsSeatChairConjured(RE::TESObjectREFR* a_ref);
		void ReleaseSeatChair();
		bool SeatClothes(RE::Actor* a_actor, const json& a_value, bool a_dress);

		// ---- swap places at the end of a seated watch (SceneSwap.cpp; docs/api.md section 12, "Swap places")
		// One handoff at a time, step by step, each step acked before the next; one 15 s deadline. Game thread only.
		bool SwapBusy();                                 // a swap is under way: the watch poll and the mod events stay out
		void SwapBound(std::uint32_t a_id);              // Decide bound the player's thread of the swap (step 4's ack)
		void SwapLost(const char* a_why);                // ... or stopped it before binding
		void SwapTick();                                 // each poll of the swap's story: the leaver's seat thread
		void SwapSceneEnded();                           // the swap's story scene ended: the leaver gets up
		void SwapReset();                                // a game loads
		// the page ends a watch story right after a passing swap_check: true = its summons go on to the swap's story
		bool SwapCarriesSummons(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat);
		RE::Actor* NpcSeatActor();                       // the leaver, seated in their own thread (null when not)
		void NpcSeatState(json& a_state);                // state.seat and the leaver's entry in state.actors
		bool NpcSeatOp(const json& a_args, std::string& a_err);   // page op "seat" in the swap's story
		std::vector<RE::Actor*> StoryActors();           // Actors(), and the leaver on their seat (beat ops reach them)
	}
	using namespace detail;
}
