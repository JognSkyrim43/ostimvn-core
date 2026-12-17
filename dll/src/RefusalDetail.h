#pragma once
// Why a new thread was refused for "sexes" or "requirements" (Seating.cpp NoteRefusal): which slot of the start scene
// (or of the story's pairing) no actor can take, and why each actor can't. The pure part, unit-tested in
// dll/tests/RefusalDetail.cpp; the game facts (types, sexes, actor requirements) are read by the caller.
//
// OStim's check per slot (Trait::ActorCondition::fulfills): the actor type must equal the slot's; with unrestricted
// navigation that is all; with "intended sex only" the sexes must match ('B', a female OStim lets take male roles,
// matches both); every requirement of the slot must be in the actor's requirement set. A requirement the caller could
// not tell (nullopt, or not in `meets`) makes the actor a "maybe", never a cause.

#include <algorithm>
#include <cstddef>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace OSV::RefusalDetail
{
	struct Slot
	{
		std::string              type = "npc";
		char                     sex = '*';   // 'M', 'F', '*' any
		std::vector<std::string> requirements;
	};

	struct Actor
	{
		std::string name;
		std::string type;      // OStim's actor type ("" = none)
		char        sex = 'M';  // 'M', 'F', 'B' (counts as both)
		std::map<std::string, std::optional<bool>> meets;   // requirement -> in the actor's set; nullopt / absent: unknown
	};

	struct Rules
	{
		bool sexes = true;          // slot sexes count (a pairing always; a scene with OStim's "intended sex only")
		bool requirements = true;   // the slots' actor requirements count (a scene without unrestricted navigation)
	};

	struct Result
	{
		std::vector<std::string> lines;   // the slot and actor lines (no prefix)
		std::string              brief;   // one short reason for a notification
	};

	enum class Fit { Yes, Maybe, No };

	struct Check
	{
		Fit                      fit = Fit::Yes;
		bool                     typeOk = true, sexOk = true;
		std::vector<std::string> missing, unknown;
	};

	inline std::string SexWord(char a_sex)
	{
		return a_sex == 'M' ? "male" : a_sex == 'F' ? "female" : a_sex == 'B' ? "female, takes male roles" : "any sex";
	}

	inline std::string Join(const std::vector<std::string>& a_list, const char* a_sep = ", ")
	{
		std::string out;
		for (const auto& s : a_list) out += (out.empty() ? "" : a_sep) + s;
		return out;
	}

	inline Check CheckOne(const Slot& a_slot, const Actor& a_actor, const Rules& a_rules)
	{
		Check c;
		c.typeOk = a_actor.type == a_slot.type;
		c.sexOk = !a_rules.sexes || a_slot.sex == '*' || a_actor.sex == 'B' || a_actor.sex == a_slot.sex;
		if (a_rules.requirements)
			for (const auto& r : a_slot.requirements) {
				const auto it = a_actor.meets.find(r);
				if (it == a_actor.meets.end() || !it->second) c.unknown.push_back(r);
				else if (!*it->second) c.missing.push_back(r);
			}
		c.fit = !c.typeOk || !c.sexOk || !c.missing.empty() ? Fit::No : c.unknown.empty() ? Fit::Yes : Fit::Maybe;
		return c;
	}

	// Some order of the actors puts each in a slot it fits (a_maybe: unknown requirements count as met)
	inline bool Assignable(const std::vector<std::vector<Check>>& a_checks, bool a_maybe)
	{
		const auto n = a_checks.size();
		std::vector<std::size_t> idx(n);
		std::iota(idx.begin(), idx.end(), std::size_t{ 0 });
		do {
			bool ok = true;
			for (std::size_t s = 0; s < n && ok; ++s) {
				const auto f = a_checks[s][idx[s]].fit;
				ok = f == Fit::Yes || (a_maybe && f == Fit::Maybe);
			}
			if (ok) return true;
		} while (n <= 8 && std::next_permutation(idx.begin(), idx.end()));
		return false;
	}

	// a_slotWord: "slot" or "pairing slot"; a_scene: the start scene's id ("" for the pairing); a_ostimSaid: OStim's own
	// check refused it (requirements), so a case the mirror can't explain says so
	inline Result Diagnose(const std::vector<Slot>& a_slots, const std::vector<Actor>& a_actors, const Rules& a_rules,
		const std::string& a_slotWord, const std::string& a_scene, bool a_ostimSaid)
	{
		Result out;
		const auto a_of = a_scene.empty() ? std::string() : " of " + a_scene;
		const auto sceneName = a_scene.empty() ? std::string("it") : a_scene;
		const auto label = [&](std::size_t i) { return a_slotWord + " " + std::to_string(i + 1); };
		{
			std::vector<std::string> who;
			for (const auto& a : a_actors) who.push_back(a.name + " (" + (a.type.empty() ? std::string("no type") : a.type) + ", " + SexWord(a.sex) + ")");
			out.lines.push_back("Actors: " + Join(who));
		}
		if (a_slots.size() != a_actors.size()) {
			out.brief = std::to_string(a_slots.size()) + " slots" + a_of + ", " + std::to_string(a_actors.size()) + " actors";
			out.lines.push_back("=> " + out.brief);
			return out;
		}
		std::vector<std::vector<Check>> checks(a_slots.size());
		std::optional<std::size_t> empty;   // the first slot no actor can take
		for (std::size_t s = 0; s < a_slots.size(); ++s) {
			const auto& slot = a_slots[s];
			std::vector<std::string> yes, no;
			for (const auto& a : a_actors) {
				auto c = CheckOne(slot, a, a_rules);
				if (c.fit == Fit::Yes) yes.push_back(a.name);
				else if (c.fit == Fit::Maybe) yes.push_back(a.name + " (" + Join(c.unknown) + " not checked)");
				else {
					std::vector<std::string> why;
					if (!c.typeOk) why.push_back("type " + (a.type.empty() ? std::string("none") : a.type));
					if (!c.sexOk) why.push_back(SexWord(a.sex));
					if (!c.missing.empty()) why.push_back("lacks " + Join(c.missing));
					no.push_back(a.name + " (" + Join(why, "; ") + ")");
				}
				checks[s].push_back(std::move(c));
			}
			if (yes.empty() && !empty) empty = s;
			std::string head = label(s) + " (" + slot.type;
			if (a_rules.sexes) head += ", " + SexWord(slot.sex);
			if (a_rules.requirements && !slot.requirements.empty()) head += "; needs " + Join(slot.requirements);
			head += "): ";
			head += yes.empty() ? "no actor fits" : "fits " + Join(yes);
			if (!no.empty()) head += "; not " + Join(no);
			out.lines.push_back(head);
		}
		if (empty) {
			const auto  s = *empty;
			const auto& slot = a_slots[s];
			const auto& row = checks[s];
			const bool anyType = std::ranges::any_of(row, [](const Check& c) { return c.typeOk; });
			const bool anySex = std::ranges::any_of(row, [](const Check& c) { return c.typeOk && c.sexOk; });
			if (!anyType) out.brief = label(s) + a_of + " needs actor type " + slot.type;
			else if (!anySex) out.brief = label(s) + a_of + " is for a " + SexWord(slot.sex) + " actor";
			else {
				// what every actor of the right type and sex lacks; else what any of them lacks
				std::optional<std::set<std::string>> all;
				std::set<std::string>                any;
				for (const auto& c : row) {
					if (!c.typeOk || !c.sexOk) continue;
					const std::set<std::string> m(c.missing.begin(), c.missing.end());
					any.insert(m.begin(), m.end());
					if (!all) all = m;
					else std::erase_if(*all, [&](const std::string& r) { return !m.contains(r); });
				}
				const auto& pick = all && !all->empty() ? *all : any;
				out.brief = label(s) + a_of + " needs " + Join(std::vector<std::string>(pick.begin(), pick.end()));
			}
		} else if (!Assignable(checks, true)) {
			out.brief = "no order of the actors fills every slot" + a_of;
		} else if (!Assignable(checks, false)) {
			std::set<std::string> unknown;
			for (const auto& row : checks)
				for (const auto& c : row) unknown.insert(c.unknown.begin(), c.unknown.end());
			out.brief = "OStim refused " + sceneName + "; not checked here: " + Join(std::vector<std::string>(unknown.begin(), unknown.end()));
		} else {
			out.brief = a_ostimSaid ? "OStim refused " + sceneName + " (its own actor check; no cause found here)" : "the actors don't fit " + sceneName;
		}
		out.lines.push_back("=> " + out.brief);
		return out;
	}
}
