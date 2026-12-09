// A script's `requires` judged against GateFacts (Requires.h). No game calls: Gates.cpp fills the facts.
#include "Requires.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace OSV::Scripts::detail
{
	bool Compare(double a_value, const json& a_cond)
	{
		std::string s = a_cond.is_string() ? a_cond.get<std::string>() : a_cond.dump();
		std::erase_if(s, [](char c) { return std::isspace(static_cast<unsigned char>(c)); });
		std::string op = "==";
		for (const char* o : { ">=", "<=", "==", "!=", ">", "<" }) {
			if (s.rfind(o, 0) == 0) {
				op = o;
				s = s.substr(std::strlen(o));
				break;
			}
		}
		double v = 0;
		try { v = std::stod(s); } catch (...) { return false; }
		if (op == ">=") return a_value >= v;
		if (op == "<=") return a_value <= v;
		if (op == ">") return a_value > v;
		if (op == "<") return a_value < v;
		if (op == "!=") return a_value != v;
		return a_value == v;
	}

	const std::map<std::string, std::uint32_t>& PlaceKeywords()
	{
		static const std::map<std::string, std::uint32_t> kPlaces = {
			{ "inn", 0x01CB87 }, { "home", 0x0FC1A3 }, { "house", 0x01CB85 }, { "dwelling", 0x0130DC }, { "city", 0x013168 },
			{ "town", 0x013166 }, { "settlement", 0x013167 }, { "store", 0x01CB86 }, { "temple", 0x01CD56 }, { "castle", 0x01CD57 },
			{ "guild", 0x01CD5A }, { "farm", 0x018EF0 }, { "mine", 0x018EF1 }, { "jail", 0x01CD59 }, { "dungeon", 0x0130DB }, { "camp", 0x0130DF }
		};
		return kPlaces;
	}

	// requires.where: the player's place and situation, as the quest plugin's conditions read them (js/quest-core.js
	// PLACES). true when every given part holds
	bool WherePasses(const json& a_w, const WhereFacts& a_f)
	{
		if (!a_f.player || !a_w.is_object()) return true;
		if (a_w.contains("places") && a_w["places"].is_array() && !a_w["places"].empty()) {
			bool any = false;
			for (const auto& p : a_w["places"])
				if (p.is_string() && a_f.placesHere.contains(p.get<std::string>())) any = true;
			if (!any) return false;
		}
		const auto flag = [&](const char* k, bool v) { return !(a_w.contains(k) && a_w[k].is_boolean()) || a_w[k].get<bool>() == v; };
		if (!flag("indoors", a_f.indoors)) return false;
		if (!flag("sneaking", a_f.sneaking) || !flag("riding", a_f.riding) || !flag("fighting", a_f.fighting)) return false;
		if (a_w.contains("weather") && a_w["weather"].is_string()) {
			const auto w = a_w["weather"].get<std::string>();
			for (const char* k : { "clear", "cloudy", "rain", "snow" })
				if (w == k && !a_f.weather.contains(k)) return false;
		}
		return true;
	}

	std::string RequiresWhy(const json& rq, const json& cast, const GateFacts& f)
	{
		if (!rq.is_object()) return {};
		const auto bound = [&](const std::string& r) { return f.boundRoles.contains(r); };
		const auto StrOf = [](const json& a_j, const char* a_key) {
			if (!a_j.is_object()) return std::string();
			const auto it = a_j.find(a_key);
			return it != a_j.end() && it->is_string() ? it->get<std::string>() : std::string();
		};

		if (rq.contains("quest")) {
			for (auto& [ref, cond] : rq["quest"].items()) {
				const auto q = f.questStage.find(ref);
				if (q == f.questStage.end() || !Compare(q->second, cond)) return "quest";
			}
		}
		if (rq.contains("global")) {
			for (auto& [ref, cond] : rq["global"].items()) {
				const auto g = f.global.find(ref);
				if (g == f.global.end() || !Compare(g->second, cond)) return "global";
			}
		}
		if (rq.contains("follower")) {
			const auto list = rq["follower"].is_array() ? rq["follower"] : json::array({ rq["follower"] });
			for (const auto& r : list)
				if (!r.is_string() || !f.followers.contains(r.get<std::string>())) return "not-follower";
		}
		if (rq.contains("rank")) {
			for (auto& [r, cond] : rq["rank"].items()) {
				const auto k = f.rank.find(r);
				if (!bound(r) || k == f.rank.end() || !Compare(k->second, cond)) return "rank";
			}
		}
		if (rq.contains("item")) {
			for (auto& [ref, n] : rq["item"].items()) {
				const auto i = f.items.find(ref);
				if (i == f.items.end() || !n.is_number() || i->second < n.get<int>()) return "item";
			}
		}
		if (rq.contains("hour") && rq["hour"].is_array() && rq["hour"].size() == 2 && rq["hour"][0].is_number() && rq["hour"][1].is_number()) {
			const float h = f.hour;
			const float from = rq["hour"][0].get<float>(), to = rq["hour"][1].get<float>();
			const bool  in = from <= to ? (h >= from && h < to) : (h >= from || h < to);   // [18, 4] wraps midnight
			if (!in) return "hour";
		}
		if (rq.contains("flags")) {
			for (auto& [k, cond] : rq["flags"].items()) {
				const auto v = f.flags.find(k);
				if (!Compare(v == f.flags.end() ? 0 : v->second, cond)) return "flags";
			}
		}
		if (rq.contains("nearby")) {
			for (auto& [r, dist] : rq["nearby"].items()) {
				const auto radius = dist.is_number() ? dist.get<float>() : 2000.0f;
				if (bound(r)) {
					const auto d = f.roleDistance.find(r);
					if (f.player && d != f.roleDistance.end() && d->second > radius) return "nearby";
				} else {
					const auto id = cast.contains(r) ? StrOf(cast[r], "id") : std::string();
					const auto d = id.empty() ? f.idDistance.end() : f.idDistance.find(id);
					if (d == f.idDistance.end() || d->second > radius) return "nearby";
				}
			}
		}
		if (rq.contains("where") && !WherePasses(rq["where"], f.where)) return "where";
		if (rq.contains("condition") && rq["condition"].is_string() && !f.condition) return "condition";
		return {};
	}

	std::string BadRequirements(const json& rq)
	{
		const auto strList = [](const json& j) { return j.is_array() && std::ranges::all_of(j, [](const json& x) { return x.is_string(); }); };
		const auto cmp = [](const json& j) { return j.is_string() || j.is_number(); };
		const auto objOf = [](const json& j, const auto& ok) { return j.is_object() && std::ranges::all_of(j.items(), [&](const auto& kv) { return ok(kv.value()); }); };
		if (!rq.is_object()) return "requires is not an object";
		for (const auto k : { "quest", "global", "rank", "flags" })
			if (rq.contains(k) && !objOf(rq[k], cmp)) return std::string("requires.") + k + " is not an object of comparisons";
		if (rq.contains("item") && !objOf(rq["item"], [](const json& j) { return j.is_number_integer(); })) return "requires.item is not an object of whole numbers";
		if (rq.contains("nearby") && !objOf(rq["nearby"], [](const json& j) { return j.is_number() || j.is_null(); })) return "requires.nearby is not an object of distances";
		if (rq.contains("follower") && !(rq["follower"].is_string() || strList(rq["follower"]))) return "requires.follower is not a role or a list of roles";
		if (rq.contains("hour") && !(rq["hour"].is_array() && rq["hour"].size() == 2 && rq["hour"][0].is_number() && rq["hour"][1].is_number())) return "requires.hour is not [from, to]";
		for (const auto k : { "condition", "furniture" })
			if (rq.contains(k) && !rq[k].is_string()) return std::string("requires.") + k + " is not a string";
		if (rq.contains("where") && !rq["where"].is_object()) return "requires.where is not an object";
		return {};
	}
}
