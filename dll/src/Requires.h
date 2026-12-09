#pragma once

// A script's `requires` (docs/api.md) judged against plain facts, without the game: Gates.cpp reads the facts a
// requires block asks about from the game (GateFacts), then RequiresWhy says which key fails. The offline harness
// (dll/tests/CoreCli.cpp) fills the same struct from JSON.
#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <set>
#include <string>

using json = nlohmann::json;   // as PCH.h

namespace OSV::Scripts::detail
{
	// What the player's surroundings are for requires.where.
	struct WhereFacts
	{
		bool                  player = true;   // no player (main menu): where passes
		std::set<std::string> placesHere;      // the requires.where.places entries the current location is (PlaceIs)
		bool                  indoors = false;
		bool                  sneaking = false;
		bool                  riding = false;
		bool                  fighting = false;
		std::set<std::string> weather;         // of "clear", "cloudy", "rain", "snow": the flags the current weather has
	};

	// The game state one requires block asks about. A key missing from a map is "no such form" (quest, global, item),
	// "role not bound" (rank) or "nobody with that id near" (idDistance).
	struct GateFacts
	{
		bool                                player = true;
		std::map<std::string, double>       questStage;     // quest form ref -> its current stage
		std::map<std::string, double>       global;         // global form ref -> its value
		std::set<std::string>               boundRoles;     // roles bound to an actor
		std::set<std::string>               followers;      // bound roles whose actor is a follower
		std::map<std::string, int>          rank;           // bound role -> RelationshipRank with the player (Lover 4 ... Archnemesis -4)
		std::map<std::string, int>          items;          // item form ref -> how many the player carries
		float                               hour = 12.0f;
		std::map<std::string, std::int32_t> flags;          // flag key -> value (a key not set: 0)
		std::map<std::string, float>        roleDistance;   // bound role -> distance to the player
		std::map<std::string, float>        idDistance;     // character id -> distance of the nearest living one ("player": 0)
		WhereFacts                          where;
		bool                                condition = false;   // the perk of requires.condition passes on its subject
	};

	// ">=20", "<3", "5" (==): does a_value pass?
	bool Compare(double a_value, const json& a_cond);
	// a place of requires.where.places that is a kind of place: its Skyrim.esm LocType keyword (spec/places.json)
	const std::map<std::string, std::uint32_t>& PlaceKeywords();
	bool WherePasses(const json& a_where, const WhereFacts& a_facts);
	// "" or the first failing key (quest, global, not-follower, rank, item, hour, flags, nearby, where, condition);
	// furniture is not judged here (OStimVN.CheckScript checks it in Papyrus)
	std::string RequiresWhy(const json& a_rq, const json& a_cast, const GateFacts& a_facts);
	// "" or what is wrong with a requires block's shape
	std::string BadRequirements(const json& rq);
}
