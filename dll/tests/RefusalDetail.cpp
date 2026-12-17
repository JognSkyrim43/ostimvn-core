#include "RefusalDetail.h"

#include <cstdio>

int main()
{
	using namespace OSV::RefusalDetail;
	const Rules scene{ true, true };
	const auto fail = [](int a_code, const Result& a_r) {
		std::printf("case %d: %s\n", a_code, a_r.brief.c_str());
		return a_code;
	};
	// as OStim's base actor properties give them: a beast race has no "mouth"; "tail" stands for a set only some have
	Actor man{ "Man", "npc", 'M', { { "foot", true }, { "mouth", true }, { "tail", false } } };
	Actor woman{ "Woman", "npc", 'F', { { "foot", true }, { "mouth", true }, { "tail", true } } };
	Actor khajiit{ "Khajiit", "npc", 'F', { { "foot", true }, { "mouth", false }, { "tail", true } } };

	// the slot no one can take is named, not slot 1: slot 1 fits the man; slot 2's only woman lacks a mouth (not her sex)
	const std::vector<Slot> mf{ { "npc", 'M', { "foot" } }, { "npc", 'F', { "mouth", "tail" } } };
	if (auto r = Diagnose(mf, { man, khajiit }, scene, "slot", "S", true); r.brief != "slot 2 of S needs mouth") return fail(1, r);

	// two women in an MF scene with intended sex only: the sex is the reason, not a requirement
	if (auto r = Diagnose(mf, { woman, khajiit }, scene, "slot", "S", false); r.brief != "slot 1 of S is for a male actor") return fail(2, r);
	// a female who takes male roles (futa) fits the male slot: nothing found, so OStim's own check is named, no guess
	Actor futa = woman;
	futa.sex = 'B';
	if (auto r = Diagnose(mf, { futa, woman }, scene, "slot", "S", true); r.brief != "OStim refused S (its own actor check; no cause found here)") return fail(3, r);

	// a creature slot with two people: the type
	const std::vector<Slot> beast{ { "npc", 'F', {} }, { "canine", '*', {} } };
	if (auto r = Diagnose(beast, { woman, man }, scene, "slot", "S", false); r.brief != "slot 2 of S needs actor type canine") return fail(4, r);

	// each slot has a candidate, but only the same actor: no order fills both
	const std::vector<Slot> two{ { "npc", '*', { "tail" } }, { "npc", '*', { "tail" } } };
	if (auto r = Diagnose(two, { woman, man }, scene, "slot", "S", true); r.brief != "no order of the actors fills every slot of S") return fail(5, r);

	// a requirement the DLL can't read is never named as the cause
	Actor unsure = man;
	unsure.meets["testicles"] = std::nullopt;
	const std::vector<Slot> t{ { "npc", 'M', { "testicles" } }, { "npc", 'F', {} } };
	if (auto r = Diagnose(t, { unsure, woman }, scene, "slot", "S", true); r.brief != "OStim refused S; not checked here: testicles") return fail(6, r);
	return 0;
}
