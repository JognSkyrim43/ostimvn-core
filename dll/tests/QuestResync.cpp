#include "QuestResync.h"

using namespace OSV;
using namespace std::chrono_literals;

static_assert(kResyncDelays.size() >= 2);
static_assert(kResyncDelays[0] > 0ms && kResyncDelays[0] < kResyncDelays[1]);
static_assert(kResyncDelays[1] <= 5000ms);   // cheap: the burst is over within seconds

int main()
{
	ResyncSet set;
	// one burst per quest: a second stage event of the same quest joins it
	if (!set.Reserve(0x1234) || set.Reserve(0x1234)) return 1;
	// another quest, and the "all quests" key, have their own
	if (!set.Reserve(0x5678) || !set.Reserve(kResyncAll) || set.Reserve(kResyncAll)) return 2;
	if (set.Size() != 3) return 3;
	// a burst that ended lets the next stage change start a new one
	set.Release(0x1234);
	if (!set.Reserve(0x1234)) return 4;
	// a save load drops every burst
	set.Clear();
	if (set.Size() != 0 || !set.Reserve(kResyncAll)) return 5;
	return 0;
}
