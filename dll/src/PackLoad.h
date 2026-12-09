#pragma once

// Loading script packs from a folder, without the game: the files, the pack.json fields, the type checks that turn a
// script off, duplicate ids (a later pack wins) and pairing versions with their inherited fields. PackLoader.cpp calls
// LoadPacks with Data/OStimVN/scripts and writes the log lines; the offline harness (dll/tests/CoreCli.cpp) calls it
// with a fixture folder and compares the result with a golden file.
#include "IdIndex.h"
#include "Requires.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace OSV::Scripts::detail
{
	// One OStim slot of a `pairing` (docs/versions.md sections 2 and 3): the actor type (lower case, "npc" for people)
	// and the sex, 'M', 'F' or '*' (any).
	struct Slot
	{
		std::string type = "npc";
		char        sex = '*';
		// a scene slot: "dom" when it is a dominant slot (tagged "dominant" in the scene file, else slot 1: OStim
		// sorts dominant actors first); setup.dominant's actors are seated there. Unused on pairing slots.
		std::string role;
	};
	using Slots = std::vector<Slot>;

	// A loaded set of packs: the scripts (versions with their inherited fields filled in), the stories (main id ->
	// its scripts, main first, then file order), version -> main, and the scripts that are off (id -> reason key).
	// nlohmann::json keeps object keys sorted, so the file order of beats and cast roles is kept apart (from the
	// ordered parse): "the first beat" and the cast's binding order are the file's, as in the Studio.
	struct Loaded
	{
		json                                            all = json::object();
		IdIndex                                         ids;
		std::map<std::string, IdIndex>                  beatIds;
		std::map<std::string, std::vector<std::string>> groups;
		std::map<std::string, std::string>              versionOf;
		std::map<std::string, std::string>              off;
		std::map<std::string, std::vector<std::string>> beatOrder;   // script -> its beat ids in file order
		std::map<std::string, std::vector<std::string>> castOrder;   // script -> its cast roles in file order (a version without a cast: its main's)
		std::map<std::string, std::string>              soloFallbacks;   // unavailable creature version -> solo version
		bool                                            pairsChecked = false;   // the scene-file pass ran (PairLocked)
		std::map<std::string, std::string>              firstScene;   // script -> the resolved opening used for seating and starting
		std::map<std::string, Slots>                    firstSlots;   // script -> that scene's slots (type, sex, dom)
		std::map<std::string, std::vector<bool>>        domSlots;     // script -> its first scene's dominant slots
		std::vector<std::string>                        newerApi;     // packs left out: pack.json "api" > kApiVersion
		std::set<std::string>                          newerApiScripts;   // ids in those packs, for ScriptStatus
		std::map<std::string, json>                     animationRequirements;  // story pack folder -> its manifest's requires
		json                                            portraitStories = json::object();  // portrait pack id -> first linking story pack's name
	};

	// a line for OStimVN.log: 'I' info, 'W' warning, 'E' error
	struct LogLine
	{
		char        level;
		std::string text;
	};
	struct LoadResult
	{
		std::shared_ptr<Loaded> state;
		std::vector<LogLine>    log;
	};
	// a_root/<pack>/pack.json + *.json (each file a map { "<script id>": script }); a_api: this build's kApiVersion
	LoadResult LoadPacks(const std::filesystem::path& a_root, int a_api);

	// the fields a version takes from its main script unless it sets them (spec/script.schema.json x-inherited)
	const std::vector<std::string>& InheritedFields();
	std::string StoryOf(const Loaded& a_st, const std::string& a_id);
	std::string StrOf(const json& a_j, const char* a_key);
	double NumOf(const json& a_j, const char* a_key, double a_default);
	std::string ParsePairing(const json& a_p, Slots& a_out);
	Slots PairingOf(const json& a_sc);
	std::string SlotsText(const Slots& a_slots);
	std::string WhoText(Slots a_slots);
}
