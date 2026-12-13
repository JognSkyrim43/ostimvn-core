#include "SwapPlan.h"

#include <string>
#include <vector>

int main()
{
	using namespace OSV::SwapPlan;
	const int P = 0x14, A = 0x1A692, B = 0xA2C8E, C = 0x1A696;

	// the player takes the leaver's slot, whichever slot that is; the others keep theirs (live order, not cast order)
	if (Arrange<int>({ A, B }, A, P) != std::vector<int>{ P, B }) return 1;
	if (Arrange<int>({ A, B }, B, P) != std::vector<int>{ A, P }) return 2;
	if (Arrange<int>({ B, A }, A, P) != std::vector<int>{ B, P }) return 3;   // OStim reordered the slots since the start
	if (Arrange<int>({ C, A, B }, A, P) != std::vector<int>{ C, P, B }) return 4;
	// the leaver must be in the thread, the player not yet
	if (Arrange<int>({ A, B }, C, P)) return 5;
	if (Arrange<int>({ P, B }, B, P)) return 6;
	if (Arrange<int>({ A, B }, P, P)) return 7;

	// same node or rebuild: the live node's slot sexes against the actors after the swap (M0: OStim plays a wrong-sex
	// node after a migration without a check). MF node, the male slot first.
	const std::vector<char> mf{ 'M', 'F' }, ff{ 'F', 'F' }, mm{ 'M', 'M' };
	if (ModeFor(mf, { 'M', 'F' }, true) != Mode::Same) return 10;      // male player replaces the man
	if (ModeFor(mf, { 'F', 'F' }, true) != Mode::Rebuild) return 11;   // female player replaces the man
	if (ModeFor(mf, { 'M', 'M' }, true) != Mode::Rebuild) return 12;   // male player replaces the woman
	if (ModeFor(mf, { 'M', 'F' }, false) != Mode::Rebuild) return 13;  // a slot's type or actor requirement fails
	if (ModeFor(ff, { 'M', 'F' }, true) != Mode::Rebuild) return 14;   // FF + male player: rebuild (M3)
	if (ModeFor(ff, { 'F', 'F' }, true) != Mode::Same) return 15;
	if (ModeFor(mm, { 'M', 'F' }, true) != Mode::Rebuild) return 16;
	if (ModeFor(mm, { 'M', 'M' }, true) != Mode::Same) return 17;
	// a female OStim lets take a male slot (futa uses the male role) fits either; an any-sex slot fits anyone
	if (ModeFor(mf, { 'B', 'F' }, true) != Mode::Same) return 18;
	if (ModeFor(ff, { 'F', 'B' }, true) != Mode::Same) return 19;
	if (ModeFor({ '*', 'F' }, { 'M', 'F' }, true) != Mode::Same) return 20;
	// an unknown node (no scene file read, or another actor count) is never kept
	if (ModeFor({}, { 'M', 'F' }, true) != Mode::Rebuild) return 21;
	if (ModeFor(mf, { 'M', 'F', 'F' }, true) != Mode::Rebuild) return 22;
	if (std::string(ModeName(Mode::Same)) != "same" || std::string(ModeName(Mode::Rebuild)) != "rebuild") return 23;
	return 0;
}
