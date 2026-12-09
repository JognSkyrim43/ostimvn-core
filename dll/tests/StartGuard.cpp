#include "HeadGear.h"
#include "StartGuard.h"

#include <chrono>
#include <functional>
#include <vector>

int main()
{
	using namespace OSV;
	using namespace std::chrono_literals;
	using StartGuard::Cast;
	if (StartGuard::kWaitMs != 10000) return 1;
	if (!HeadGear::Takes(0, 0x2u | 0x1000u, false) || HeadGear::Takes(0, 0x2u, false) || HeadGear::Takes(0, 1u, true)) return 5;
	if (!HeadGear::Reaches(0) || HeadGear::Reaches(0x4u)) return 6;

	// The fake game thread: Query only queues (never runs or waits for) the refresh; the "frame" runs the queue later.
	std::vector<std::function<void()>> queue;
	StartGuard::Readiness r;
	std::string world;   // what the game thread would read ("" = ready)
	std::uint64_t gen = 1;   // the load generation the polls and refreshes belong to
	const auto t0 = StartGuard::Clock::time_point{} + 1h;
	auto now = t0;
	const auto post = [&](Cast a_key) { queue.push_back([&, key = std::move(a_key)] { r.Publish(key, gen, world, now); }); };
	const auto frame = [&] { auto q = std::move(queue); queue.clear(); for (auto& f : q) f(); };
	const Cast cast{ 0x14, 0x1A2B3 };

	// no waiting: the first poll has no snapshot, answers "pending" at once and queues exactly one refresh
	if (r.Query(cast, gen, now, post) != StartGuard::kPending || queue.size() != 1) return 10;
	// a second poll before the game thread ran does not queue another task
	if (r.Query(cast, gen, now + 50ms, post) != StartGuard::kPending || queue.size() != 1) return 11;

	// pending -> ready: the next frame publishes; the next poll (0.1 s later) passes, so a start with everyone loaded
	// goes through on the second poll
	now = t0 + 16ms;
	frame();
	if (r.Query(cast, gen, t0 + 100ms, post) != "" || queue.size() != 1) return 12;   // and asks for a newer snapshot

	// a blocked world reports why, then turns ready once the game thread sees it ready
	world = "fade";
	now = t0 + 116ms;
	frame();
	if (r.Query(cast, gen, t0 + 200ms, post) != "fade") return 13;
	world = "";
	now = t0 + 216ms;
	frame();
	if (r.Query(cast, gen, t0 + 300ms, post) != "") return 14;

	// freshness: a snapshot older than kFreshMs is not trusted (pending), even when it said ready
	now = t0 + 316ms;
	frame();
	if (r.Query(cast, gen, now + std::chrono::milliseconds(StartGuard::kFreshMs) + 1ms, post) != StartGuard::kPending) return 15;

	// the snapshot belongs to its cast: another cast (any order, duplicates) gets pending and its own refresh
	frame();
	const Cast other{ 0x14, 0x555 };
	queue.clear();
	if (r.Query(other, gen, now, post) != StartGuard::kPending || queue.size() != 1) return 16;
	frame();
	if (r.Query(Cast{ 0x555, 0x14, 0x555 }, gen, now + 10ms, post) != "") return 17;

	// a refresh that never ran (dropped) is queued again after kRetryMs, not before
	queue.clear();
	const auto lost = now + 20ms;
	r.Query(cast, gen, lost, post);
	const auto queued = queue.size();
	queue.clear();
	r.Query(cast, gen, lost + 100ms, post);
	if (queued != 1 || !queue.empty()) return 18;
	r.Query(cast, gen, lost + std::chrono::milliseconds(StartGuard::kRetryMs) + 1ms, post);
	if (queue.size() != 1) return 19;

	// a load in between: the old game's fresh "ready" snapshot does not answer for the loaded game, and its refresh
	// still in flight does not stop the new game from asking for its own
	frame();
	queue.clear();
	r.Query(cast, gen, now, post);
	frame();
	if (r.Query(cast, gen, now + 10ms, post) != "") return 20;
	queue.clear();
	r.Query(cast, gen, now + 20ms, post);   // a refresh of the old game, queued and never run (the load came first)
	queue.clear();
	gen = 2;
	if (r.Query(cast, gen, now + 30ms, post) != StartGuard::kPending || queue.size() != 1) return 21;
	frame();
	if (r.Query(cast, gen, now + 40ms, post) != "") return 22;
	return 0;
}
