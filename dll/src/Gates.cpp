// A script's `requires` (docs/api.md): the game state a story needs (quest stages, globals, followers, rank, items,
// hour, flags, who is nearby, where the player is, a condition), and its required furniture. This file reads that
// state from the game (FactsFor); Requires.cpp judges it, without the game (the offline harness runs it too).
#include "ScriptsInternal.h"
#include "Summon.h"

namespace OSV::Scripts
{
	namespace
	{
		// "Skyrim.esm|0A2C8E" -> the form
		RE::TESForm* FormOf(const std::string& a_ref) { return LookupFormRef(a_ref); }

		// RelationshipRank as Papyrus counts it: Lover 4 ... Acquaintance 0 ... Archnemesis -4
		int RankOf(RE::Actor* a_a, RE::Actor* a_b)
		{
			const auto n1 = a_a ? a_a->GetActorBase() : nullptr;
			const auto n2 = a_b ? a_b->GetActorBase() : nullptr;
			if (!n1 || !n2) return 0;
			const auto rel = RE::BGSRelationship::GetRelationship(n1, n2);
			if (!rel) return 0;
			return 4 - static_cast<int>(rel->level.underlying());
		}

		int ItemCount(RE::TESBoundObject* a_item)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc || !a_item) return 0;
			const auto counts = pc->GetInventoryCounts([a_item](RE::TESBoundObject& o) { return &o == a_item; });
			const auto it = counts.find(a_item);
			return it == counts.end() ? 0 : it->second;
		}
	}

	namespace detail
	{
		// character ids compare in any letter case (the checker's 6-hex rule): "Skyrim.esm|0a2c8e" is "Skyrim.esm|0A2C8E"
		bool SameIdNoCase(const std::string& a_a, const std::string& a_b) { return a_a.size() == a_b.size() && Lower(a_a) == Lower(a_b); }
	}

	namespace
	{
		RE::Actor* NearbyById(const std::string& a_id, float a_radius)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto pl = RE::ProcessLists::GetSingleton();
			if (!pc || !pl) return nullptr;
			if (FoldId(a_id) == "player") return pc;
			for (auto& h : pl->highActorHandles) {
				const auto a = h.get().get();
				if (a && !a->IsDead() && !a->IsDisabled() && SameIdNoCase(Characters::IdOf(a), a_id) &&
					a->GetPosition().GetDistance(pc->GetPosition()) <= a_radius && Summon::Available(a->GetFormID())) return a;
			}
			return nullptr;
		}
	}

	bool IsFollower(RE::Actor* a_actor)
	{
		if (!a_actor) return false;
		if (a_actor->IsPlayerTeammate()) return true;
		const auto faction = RE::TESForm::LookupByID<RE::TESFaction>(0x0005C84E);   // CurrentFollowerFaction
		return faction && a_actor->GetFactionRank(faction, false) >= 0;
	}

	namespace
	{
		// a place of requires.where.places: a kind ("inn": its LocType keyword on the location itself, Requires.cpp
		// PlaceKeywords) or a location id (it or one of its children), as the quest plugin's conditions read them
		// (js/quest-core.js PLACES: LocationHasKeyword, GetInCurrentLoc)
		bool PlaceIs(const RE::BGSLocation* a_loc, const std::string& a_place)
		{
			if (!a_loc) return false;
			if (const auto it = PlaceKeywords().find(a_place); it != PlaceKeywords().end()) {
				const auto kw = RE::TESForm::LookupByID<RE::BGSKeyword>(it->second);
				return kw && a_loc->HasKeyword(kw);
			}
			const auto want = FormOf(a_place) ? FormOf(a_place)->As<RE::BGSLocation>() : nullptr;
			for (auto l = a_loc; l && want; l = l->parentLoc)
				if (l == want) return true;
			return false;
		}

		// the player's surroundings that a requires.where block asks about (Requires.cpp WherePasses judges them)
		WhereFacts WhereNow(const json& a_w)
		{
			WhereFacts f;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			f.player = pc != nullptr;
			if (!pc || !a_w.is_object()) return f;
			if (a_w.contains("places") && a_w["places"].is_array()) {
				const auto loc = pc->GetCurrentLocation();
				for (const auto& p : a_w["places"])
					if (p.is_string() && PlaceIs(loc, p.get<std::string>())) f.placesHere.insert(p.get<std::string>());
			}
			const auto cell = pc->GetParentCell();
			f.indoors = cell && cell->IsInteriorCell();
			f.sneaking = pc->IsSneaking();
			f.riding = pc->IsOnMount();
			f.fighting = pc->IsInCombat();
			if (a_w.contains("weather") && a_w["weather"].is_string()) {
				const auto sky = RE::Sky::GetSingleton();
				const auto wx = sky ? sky->currentWeather : nullptr;
				using F = RE::TESWeather::WeatherDataFlag;
				const auto has = [&](F a_f) { return wx && wx->data.flags.any(a_f); };
				if (has(F::kPleasant)) f.weather.insert("clear");
				if (has(F::kCloudy)) f.weather.insert("cloudy");
				if (has(F::kRainy)) f.weather.insert("rain");
				if (has(F::kSnow)) f.weather.insert("snow");
			}
			return f;
		}

		// the distance of the nearest living actor with this character id (any letter case); the player is always near
		std::optional<float> NearestById(const std::string& a_id)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto pl = RE::ProcessLists::GetSingleton();
			if (!pc || !pl) return std::nullopt;
			if (FoldId(a_id) == "player") return -std::numeric_limits<float>::infinity();
			std::optional<float> best;
			for (auto& h : pl->highActorHandles) {
				const auto a = h.get().get();
				if (a && !a->IsDead() && SameIdNoCase(Characters::IdOf(a), a_id)) {
					const auto d = a->GetPosition().GetDistance(pc->GetPosition());
					if (!best || d < *best) best = d;
				}
			}
			return best;
		}

		// the game state a requires block asks about (all but furniture), for Requires.cpp RequiresWhy
		GateFacts FactsFor(const json& rq, const json& cast, const std::map<std::string, RE::Actor*>& roles,
			const std::function<std::int32_t(const std::string&)>& readFlag = {})
		{
			GateFacts f;
			if (!rq.is_object()) return f;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			f.player = pc != nullptr;
			auto role = [&](const std::string& r) -> RE::Actor* { return roles.contains(r) ? roles.at(r) : nullptr; };
			for (const auto& [r, a] : roles)
				if (a) f.boundRoles.insert(r);

			if (rq.contains("quest")) {
				for (auto& [ref, cond] : rq["quest"].items())
					if (const auto q = FormOf(ref) ? FormOf(ref)->As<RE::TESQuest>() : nullptr) f.questStage[ref] = q->GetCurrentStageID();
			}
			if (rq.contains("global")) {
				for (auto& [ref, cond] : rq["global"].items())
					if (const auto g = FormOf(ref) ? FormOf(ref)->As<RE::TESGlobal>() : nullptr) f.global[ref] = g->value;
			}
			if (rq.contains("follower")) {
				const auto list = rq["follower"].is_array() ? rq["follower"] : json::array({ rq["follower"] });
				for (const auto& r : list)
					if (r.is_string() && IsFollower(role(r.get<std::string>()))) f.followers.insert(r.get<std::string>());
			}
			if (rq.contains("rank")) {
				for (auto& [r, cond] : rq["rank"].items())
					if (role(r)) f.rank[r] = RankOf(role(r), pc);
			}
			if (rq.contains("item")) {
				for (auto& [ref, n] : rq["item"].items()) {
					const auto form = FormOf(ref);
					if (const auto b = form ? form->As<RE::TESBoundObject>() : nullptr) f.items[ref] = ItemCount(b);
				}
			}
			if (rq.contains("hour")) {
				const auto cal = RE::Calendar::GetSingleton();
				f.hour = cal ? cal->GetHour() : 12.0f;
			}
			if (rq.contains("flags")) {
				for (auto& [k, cond] : rq["flags"].items()) f.flags[k] = readFlag ? readFlag(k) : GetFlag(k);
			}
			if (rq.contains("nearby")) {
				for (auto& [r, dist] : rq["nearby"].items()) {
					if (const auto a = role(r)) {
						if (pc) f.roleDistance[r] = a->GetPosition().GetDistance(pc->GetPosition());
					} else if (const auto id = cast.contains(r) ? StrOf(cast[r], "id") : std::string(); !id.empty()) {
						if (const auto d = NearestById(id)) f.idDistance[id] = *d;
					}
				}
			}
			if (rq.contains("where")) f.where = WhereNow(rq["where"]);
			if (rq.contains("condition") && rq["condition"].is_string()) {
				const auto form = FormOf(rq["condition"].get<std::string>());
				const auto perk = form ? form->As<RE::BGSPerk>() : nullptr;
				RE::Actor* subject = nullptr;
				for (auto& [r, a] : roles)
					if (a && a != pc) { subject = a; break; }
				f.condition = perk && perk->perkConditions.IsTrue(subject ? subject : pc, pc);
			}
			return f;
		}
	}

	namespace detail
	{
		// the script's `requires` (all but furniture, which OStimVN.CheckScript checks in Papyrus): "" or the key
		std::string RequiresWhy(const json& rq, const json& cast, const std::map<std::string, RE::Actor*>& roles)
		{
			return RequiresWhy(rq, cast, FactsFor(rq, cast, roles));
		}
	}

	bool LocationIs(const RE::BGSLocation* a_loc, const std::string& a_place) { return PlaceIs(a_loc, a_place); }
	bool PlayerWherePasses(const json& a_where) { return WherePasses(a_where, WhereNow(a_where)); }

	json CheckRequirements(const std::string& a_script, const json& a_list, const std::map<std::string, RE::Actor*>& a_roles,
		const std::function<std::int32_t(const std::string&)>& a_readFlag)
	{
		const auto st = State();
		const auto& sc = st->all.at(st->ids.Resolve(a_script));
		const auto cast = sc.value("cast", json::object());
		auto passes = json::array();
		for (const auto& rq : a_list)
			passes.push_back(BadRequirements(rq).empty() && !rq.contains("furniture") &&
				RequiresWhy(rq, cast, FactsFor(rq, cast, a_roles, a_readFlag)).empty());
		return passes;
	}

	std::string RequiredFurniture(const std::string& a_id)
	{
		const auto sc = Get(a_id);
		if (!sc.is_object()) return {};
		const auto rq = sc.value("requires", json::object());
		if (rq.is_object() && rq.contains("furniture") && rq["furniture"].is_string()) return rq["furniture"].get<std::string>();
		const auto f = Setup(a_id).value("furniture", json());
		if (!f.is_object() || f.find("required") == f.end() || f["required"] != true) return {};
		return f.contains("type") && f["type"].is_string() ? f["type"].get<std::string>() : std::string("bed");
	}

	std::vector<RE::Actor*> NearbyCharacters(const std::vector<std::string>& a_ids, float a_radius)
	{
		std::vector<RE::Actor*> out;
		for (const auto& id : a_ids)
			if (const auto a = NearbyById(id, a_radius)) out.push_back(a);
		return out;
	}
}
