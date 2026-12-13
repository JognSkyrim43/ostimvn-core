#pragma once

// Quests made without code (docs/quests.md): a pack's quests.json and the light plugin the Studio exports from it.
// The plugin holds the quest, its journal and objectives, and per start either a player dialogue line (Talk to) or
// an Activate entry in the quest's perk (Interact: a prompt such as "Pet" on the actor, which casts the start's spell
// on it) or a lesser power the player casts at the actor (Cast a spell), with its conditions; it has no scripts. These
// files (QuestLoad, QuestStarts, QuestState.cpp) do what the scripts would have done:
//   - the player picks a start's line (TESTopicInfoEvent, topic end, for an INFO quests.json names), or presses its
//     prompt (TESMagicEffectApplyEvent: the start's effect lands on the actor, cast by the player): the start's story
//     plays with that actor (OStimVN.CheckScript, then OStimVN.StartScriptWith, the same Papyrus a dialogue fragment
//     or an effect script calls); a start without a story applies its end effects at once, with dialogue flags
//     applied at topic begin so Skyrim can evaluate follow-up choices against the updated gates;
//   - a start has several stories: the first that can play (CheckScript in order), or a menu of those that can play
//     (the overlay's story menu: osv_event "menu", op "menu"), the player's pick plays;
//   - a game loads (or the quests reload): the player gets each quest's perk, so its prompts can show; while a quest
//     runs the player has the powers of its spell starts (taken away once it completes or stops);
//   - the end effects can turn an actor into another form or back (Transform.cpp);
//   - the story reaches its end (OSV_ScriptEnd with 1, Scripts::SendEvent): the start's onEnd (quest stages through
//     Papyrus Quest.SetStage / CompleteQuest on the quest, flags through Scripts::ApplySets);
//   - a quest's stage changes, it starts, or a game loads: its objectives follow the stage (shown from their stage on,
//     completed once a later stage is reached), and a quest that started without its start-up stage gets it;
//   - flags change: each start with flag conditions has a global in the plugin (its INFO checks GetGlobalValue == 1),
//     set to 1 while the flags pass;
//   - a start with a cooldown has a float global (the day it is ready again; its conditions compare it with
//     GameDaysPassed): its end sets it to now + the hours, or to never for "once";
//   - affection: an actor's value is its rank in a hidden faction of the plugin (conditions read GetFactionRank);
//     the end effects raise or lower it, the player gets a notice, and a vanilla relationship rank follows
//     (Actor.SetRelationshipRank: only raised unless the author allows lowering).
//   - another mod's quest changes stage, starts, or a game loads: a quest with startsAfter (docs/extend-a-mod.md)
//     starts at its first stage once each quest it names is at its stage;
//   - the end effects can set another mod's globals (onEnd.globals: a number, "+N", or "days+N" for a cooldown) and
//     another mod's quest stages (onEnd.quests with a form id: set once the player and the actor are out of OStim,
//     because that stage often starts the other mod's own scene);
//   - a start's endings: more end effects for the end beat the story reached (the Director's "end" event names it),
//     e.g. "original": hand over to the other mod's own scene (docs/extend-a-mod.md, "Their scene or yours").
//   - event starts (no player action): the player arrives somewhere (TESActorLocationChangeEvent), wakes up
//     (TESSleepStopEvent) or the clock reaches an hour (a timer): a few seconds later the first event start of that
//     kind whose conditions pass (a hidden magic effect in the plugin holds them; TESCondition::IsTrue on the start's
//     actor near the player, or on the player) plays its story or applies its end.
// Game thread, except FlagsChanged (any thread: it queues a task).
// This header is what the three files share; the API is Quests.h.
#include "Settings.h"
#include "View.h"
#include "Scene.h"
#include "Scripts.h"
#include "Quests.h"
#include "Transform.h"
#include "Summon.h"
#include "Characters.h"
#include "IdIndex.h"
#include "OverlayLanguage.h"
#include "QuestActors.h"
#include "QuestCast.h"
#include "QuestEventQueue.h"
#include "QuestEvents.h"
#include "QuestFollow.h"
#include "QuestResync.h"
#include "RunResult.h"
#include "StoryLifetime.h"

#include <deque>

// windows.h macros that clash with names below (GetObject -> GetObjectW)
#ifdef GetObject
#	undef GetObject
#endif

namespace OSV::Quests
{
	namespace detail
	{
		using Var = RE::BSScript::Variable;
		using Then = std::function<void(const Var&)>;

		struct Objective
		{
			std::uint16_t index = 0;
			std::uint16_t stage = 0;
		};
		struct QuestDef
		{
			std::string                pack, key, title;
			RE::FormID                 form = 0;
			RE::FormID                 perk = 0;   // the prompts of its Interact starts; 0 without any
			std::vector<RE::FormID>    powers;     // the spells of its Cast a spell starts
			bool                       startsWithGame = true;
			std::vector<std::pair<RE::FormID, json>> after;   // startsAfter: another mod's quest and its comparisons
			std::vector<std::uint16_t> stages;   // ascending
			std::vector<Objective>     objectives;
		};
		struct StartDef
		{
			std::string pack, quest, id, refuse, npc;
			std::vector<std::string> stories;   // story, or stories in order
			bool        follow = true;
			bool        menu = false;       // pick "menu": the player picks one of those that can play
			bool        dialogueRefusals = false;
			bool        interact = false;   // a prompt or a spell on the actor (its effect), not a dialogue line (its INFO)
			std::string on, event;          // kind and (for "script") name; info is the MGEF with its conditions
			int         at = -1;            // the hour of an "hour" event
			bool        parallelStages = false;
			bool        holdCast = false;   // the story's NPCs don't move from the decided start until OStim has them
			RE::FormID  info = 0, gate = 0;   // info: the INFO of a Talk to start, the MGEF of an Interact or spell start
			RE::FormID  spell = 0;            // the SPEL whose effect it is (its conditions are checked when it lands)
			json        flags = json::object();   // when.flags: { key: comparison }
			json        when = json::object();    // the whole when (OSVCall setup reads the gate from it)
			std::optional<json> summon;
			json        onEnd = json::object();
			json        endings = json::object();   // { "<end beat>": onEnd fields }: added when the story ends there
			IdIndex     endingIds;
			RE::FormID  cooldown = 0;           // the cooldown's global (the day the start is ready again)
			float       cooldownHours = 0.0f;   // game hours; < 0: only once
		};
		// an actor with an affection value: the faction whose rank it is, and the vanilla relationship ranks it gives
		struct AffectionDef
		{
			RE::FormID                                   faction = 0;
			std::string                                  name;
			std::vector<std::pair<std::int32_t, std::int32_t>> ranks;   // (affection needed, relationship rank), ascending
			bool                                         lower = false;   // may lower the relationship rank
			bool                                         quiet = false;   // no notices
		};
		struct Data
		{
			std::map<RE::FormID, StartDef>  starts;   // by the runtime form id of the INFO (Talk to) or the MGEF (Interact)
			std::map<RE::FormID, QuestDef>  quests;   // by the quest's runtime form id
			std::map<std::string, RE::FormID> keys;   // "<pack>|<quest key>" -> quest form id
			QuestActors npcs;                       // "<pack>:<actor key>" -> its base and placed reference
			QuestEventNames eventNames;
			std::map<std::string, AffectionDef> affection;   // "<pack>|<actor key>" -> its affection faction
			std::map<RE::FormID, std::vector<RE::FormID>> watch;   // another mod's quest -> our quests that start after it
		};
		inline QuestEventQueue            g_events;
		inline ResyncSet                  g_resync;
		std::shared_ptr<const Data> Snapshot();
		std::string StrOf(const json& a_j, const char* a_k);
		RE::FormID Resolve(const std::string& a_hex, const std::string& a_plugin);
		RE::FormID RuntimeId(const std::string& a_hex, const std::string& a_plugin);
		bool Compare(std::int32_t a_v, const json& a_cond);

		class Callback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit Callback(Then a_then) :
				_then(std::move(a_then)) {}
			void operator()(Var a_result) override
			{
				if (!_then) return;
				// the VM calls back from its own update; continue on the game thread
				SKSE::GetTaskInterface()->AddTask([then = _then, r = a_result]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			Then _then;
		};

		template <class... Args>
		bool CallStatic(const char* a_class, const char* a_fn, Then a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return false;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);   // by value: FunctionArguments needs plain types, not references
			return vm->DispatchStaticCall(a_class, a_fn, args, cb);
		}
		void Notify(const std::string& a_msg);
		bool Running(const RE::TESQuest* a_q);
		void Sync(const QuestDef& a_def);
		RE::FormID ResolveId(const std::string& a_id);
		void CheckAfter(const QuestDef& a_def);
		void RefreshGates();
		RE::Actor* ActorOf(const std::string& a_pack, const std::string& a_key);

		// Papyrus <form>.<fn>(args) on any form (an actor), with a callback on the game thread
		template <class T, class... Args>
		bool CallMethod(T* a_form, const char* a_fn, Then a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_form) return false;
			Var v;
			v.Pack(a_form);
			auto obj = v.GetObject();
			if (!obj) return false;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);
			return vm->DispatchMethodCall(obj, a_fn, args, cb);
		}
		// Papyrus <script object>.<fn>(args) on one bound script (a destination controller), callback on the game thread
		template <class... Args>
		bool CallObject(const RE::BSTSmartPointer<RE::BSScript::Object>& a_obj, const char* a_fn, Then a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_obj) return false;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new Callback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);
			return vm->DispatchMethodCall(a_obj, a_fn, args, cb);
		}
		json ApplyEnd(const StartDef& a_s, RE::Actor* a_actor = nullptr, const std::string& a_endBeat = {});
		void OnStart(const StartDef& a_s, RE::Actor* a_speaker, std::uint64_t a_generation);
		void GrantPerks();
		void Resync(RE::FormID a_quest);
		void QueueLookAgain(RE::FormID a_quest);
	}
	using namespace detail;
}
