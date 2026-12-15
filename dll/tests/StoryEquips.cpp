#include "StoryEquips.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// What a positions swap puts back on (Scene::Positions): the story's equip objects per actor, after its unequips.
int main()
{
	using namespace OSV;
	using Items = std::vector<std::pair<std::uint32_t, std::string>>;
	constexpr std::uint32_t player = 0x14, guide = 0xFE0012AB;
	StoryEquips::Ledger l;

	// slot order [player, guide]: a plug on the player, a strap-on and a ring on the guide
	l.Equip(player, "Plug");
	l.Equip(guide, "strapon");
	l.Equip(guide, "ring");
	// a later beat re-equips the same item (the College workaround): still one entry
	l.Equip(player, "plug");
	// a beat takes the ring off again: it must not come back after the swap
	l.Unequip(guide, "RING");
	// an unequip of something never put on, or by someone else, changes nothing
	l.Unequip(player, "strapon");
	l.Unequip(0x99, "plug");

	// the beat's positions now read [guide, player]: the items stay with the actor, not the slot
	if (l.Items() != Items{ { player, "plug" }, { guide, "strapon" } }) return 1;

	l.Unequip(player, "plug");
	if (l.Items() != Items{ { guide, "strapon" } }) return 2;
	l.Equip(player, "");   // an empty type is no item
	if (l.Items().size() != 1) return 3;

	l.Clear();   // the story ended
	if (!l.Items().empty()) return 4;
	return 0;
}
