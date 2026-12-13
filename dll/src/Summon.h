#pragma once

namespace OSV::Summon
{
	using Refs = std::vector<RE::FormID>;
	using Done = std::function<void(Refs, std::string)>;

	// Main thread. On a failed batch, cleanup is scheduled for every reference placed by it.
	void Spawn(const json& a_effect, const std::string& a_pack, const std::string& a_start, Done a_done);
	RE::Actor* Named(const std::string& a_pack, const std::string& a_key, const Refs& a_preferred = {});
	bool Available(RE::FormID a_id);
	bool HasNamed(const std::string& a_pack);
	void Claim(Refs& a_refs, const std::vector<RE::Actor*>& a_cast);
	void Park(const Refs& a_refs);  // an end effect waits for its first story
	void Finish(const Refs& a_refs, bool a_keep, bool a_waitForScene = false);
	void CarryToJoin(const std::string& a_watchRun, const Refs& a_refs);
	void BindJoined(const std::string& a_watchRun, const std::string& a_playerRun);
	void FinishJoined(const std::string& a_run, bool a_completed);

	void Save(SKSE::SerializationInterface* a_save, std::uint32_t a_type);
	void Load(SKSE::SerializationInterface* a_save, std::uint32_t a_version, std::uint32_t a_length);
	void Revert();
	void OnGameLoaded();
	// the desired XY on a walkable navmesh triangle near its height (null when none is near)
	std::optional<RE::NiPoint3> OnNavmesh(RE::TESObjectCELL* a_cell, RE::NiPoint3 a_pos);
}
