#pragma once

// OSV::Scripts inside: what PackLoader, Inheritance, Gates, Seating, CoSave and ModEvents.cpp share (the loaded packs,
// the pairing slots, the locks). The API is Scripts.h.
#include "Common.h"
#include "Settings.h"
#include "Scene.h"
#include "Scripts.h"
#include "Quests.h"
#include "Transform.h"
#include "Characters.h"
#include "Scenes.h"
#include "GameFormRef.h"
#include "Text.h"
#include "ReplayCast.h"
#include "IdIndex.h"
#include "RunResult.h"
#include "PackLoad.h"

#include <random>

namespace OSV::Scripts
{
	namespace detail
	{
		inline std::mutex                  g_lock;           // g_state, g_flags, g_choices, g_runSequence
		inline RunResult::Sequence g_runSequence;

		using Text::Lower;
		bool SameIdNoCase(const std::string& a_a, const std::string& a_b);
		inline std::shared_ptr<const Loaded> g_state = std::make_shared<const Loaded>();

		inline std::mutex                  g_pickLock;
		// version -> the last Choose for a new thread that picked it (OrderActors), with the load generation it was made in:
		// its actor pointers belong to that game, so a pick from before a load is never handed out
		inline std::map<std::string, std::pair<std::uint64_t, Pick>> g_lastPicks;
		json PairingJson(const Slots& a_slots);
		bool SlotsFit(const Slots& a_pairing, const Slots& a_scene);
		bool SameSlots(const Slots& a_a, const Slots& a_b);
		Slots Seat(const Slots& a_pairing, const Slots& a_scene, const std::vector<std::vector<const Slots*>>& a_beats);
		std::vector<std::string> CastIds(const Loaded& a_st, const std::string& a_id, const json& a_sc);
		std::shared_ptr<const Loaded> State();
		std::string StartSceneOf(const Loaded& a_st, const std::string& a_id);
		std::string RequiresWhy(const json& rq, const json& cast, const std::map<std::string, RE::Actor*>& roles);
	}
	using namespace detail;
}
