#include "FormRef.h"

int main()
{
	using OSV::ParseFormRef;
	// the ids packs and quests.json write, a light plugin's local id, and stoul's "0x" (the lookups accepted it before)
	auto r = ParseFormRef("Skyrim.esm|0A2C8E");
	if (!r || r->plugin != "Skyrim.esm" || r->local != 0x0A2C8E) return 1;
	r = ParseFormRef("MyMod.esl|000801");
	if (!r || r->plugin != "MyMod.esl" || r->local != 0x801) return 2;
	r = ParseFormRef("Dawnguard.esm|0x00F3E5");
	if (!r || r->local != 0xF3E5) return 3;
	r = ParseFormRef("Some.esp|FFFFFFFF");
	if (!r || r->local != 0xFFFFFFFFu) return 4;
	// not a form ref: no bar, no digits, not hex, wider than a form id
	if (ParseFormRef("player") || ParseFormRef("Skyrim.esm|") || ParseFormRef("Skyrim.esm|zz") ||
		ParseFormRef("Skyrim.esm|100000000")) return 5;
	// the first bar splits; the plugin part is taken as written
	r = ParseFormRef("|000800");
	if (!r || !r->plugin.empty() || r->local != 0x800) return 6;
	return 0;
}
