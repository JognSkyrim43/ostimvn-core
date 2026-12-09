#include "QuestEventQueue.h"

// The delayed engine events: one slot per kind (an arrival within a wake-up's 3 s used to drop the wake start),
// due starts merged into a waiting slot (an "hour" batch is gone for the day once the clock has moved on), and a load
// in between drops every slot.
int main()
{
	using Q = OSV::QuestEventQueue;
	Q q;
	if (q.Reserve(Q::kWake, { true, {} })) return 1;   // loading (the game starts in the loading state)
	q.SetLoading(false);

	// a wake-up and an arrival inside the same delay: each opens its own slot, both fire
	const auto wake = q.Reserve(Q::kWake, { true, {} });
	const auto arrive = q.Reserve(Q::kArrive, { true, {} });
	if (!wake || !arrive || *wake != *arrive) return 2;
	const auto firedWake = q.Take(Q::kWake, *wake);
	const auto firedArrive = q.Take(Q::kArrive, *arrive);
	if (!firedWake || !firedWake->all || !firedArrive || !firedArrive->all) return 3;
	if (q.Take(Q::kWake, *wake)) return 4;   // a slot fires once

	// a second "hour" batch while the first waits joins it (no second timer); both batches' starts fire
	const auto hour = q.Reserve(Q::kHour, { false, { 0x801 } });
	if (!hour || q.Reserve(Q::kHour, { false, { 0x802 } })) return 5;
	const auto due = q.Take(Q::kHour, *hour);
	if (!due || due->all || due->only != std::set<std::uint32_t>{ 0x801, 0x802 }) return 6;

	// "all starts of the kind" absorbs a narrower batch
	const auto again = q.Reserve(Q::kArrive, { false, { 0x900 } });
	q.Reserve(Q::kArrive, { true, {} });
	const auto all = again ? q.Take(Q::kArrive, *again) : std::nullopt;
	if (!all || !all->all || !all->only.empty()) return 7;

	// a load while a slot waits: the old timer's Take finds nothing, the loaded game opens its own slot
	const auto old = q.Reserve(Q::kWake, { true, {} });
	q.SetLoading(true);
	if (q.Reserve(Q::kWake, { true, {} })) return 8;
	q.SetLoading(false);
	if (!old || q.Take(Q::kWake, *old)) return 9;
	const auto fresh = q.Reserve(Q::kWake, { true, {} });
	if (!fresh || *fresh == *old || !q.Take(Q::kWake, *fresh)) return 10;
	if (!q.Accept(*fresh) || q.Accept(*old)) return 11;
	return 0;
}
