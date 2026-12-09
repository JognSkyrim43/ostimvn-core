#include "SceneEnd.h"

#include <cstdint>
#include <vector>

int main()
{
	using namespace OSV;
	// the stop window: only the scene that was asked to stop, only until its end event (epoch moves) or the timeout
	if (SceneEnd::Stopping(0, 0, 0) || SceneEnd::Stopping(0, 7, 100)) return 1;
	if (!SceneEnd::Stopping(7, 7, 0) || !SceneEnd::Stopping(7, 7, 700)) return 2;
	if (SceneEnd::Stopping(7, 8, 700)) return 3;                            // the end event came: the next scene is free
	if (SceneEnd::Stopping(7, 7, SceneEnd::kStopWindowMs)) return 4;       // OStim never closed it
	if (SceneEnd::Stopping(7, 7, -1)) return 5;

	// head items after the end: an actor back in a scene keeps the record, the others are equipped
	struct Item { std::uint32_t actor, armor; };
	std::vector<Item> items{ { 0x14, 0x12E4D }, { 0x1C19A, 0x10DD3B }, { 0x14, 0xFE004DC6 } };
	auto [now, keep] = SceneEnd::SettleHeadItems(items, [](const Item& i) { return i.actor == 0x1C19A; });
	if (now.size() != 2 || keep.size() != 1 || keep[0].armor != 0x10DD3B) return 10;
	if (now[0].armor != 0x12E4D || now[1].armor != 0xFE004DC6) return 11;   // order kept
	auto [none, all] = SceneEnd::SettleHeadItems(std::vector<Item>{}, [](const Item&) { return true; });
	if (!none.empty() || !all.empty()) return 12;
	if (SceneEnd::kHeadGearSettleMs < 1000) return 13;   // later than OStim's close and its queued redress
	return 0;
}
