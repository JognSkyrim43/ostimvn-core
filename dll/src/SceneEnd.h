#pragma once
#include <cstdint>
#include <utility>
#include <vector>

// The end of an OStim scene, as OStim NG 7.5.2a does it. StopScene starts a fade thread; ~0.7 s later OStim's own loop
// thread (not the game thread) erases the thread from its map, frees the actors (redress is queued to Papyrus), calls
// our ThreadEnded callback and deletes the Thread object. Its map is changed there under a shared lock only, so an
// OStim API call from the game thread in that window can read a Thread that is being deleted.
namespace OSV::SceneEnd
{
	// OStim VN asked OStim to stop the thread of scene epoch a_stopEpoch (0 = never), a_sinceMs ago. Until the end
	// event bumps the epoch, OStim VN makes no more calls into that thread (no polls, no page ops). If OStim never
	// closes it (it refused after all), the scene is ours again after kStopWindowMs.
	constexpr long long kStopWindowMs = 5000;   // OStim closes 0.7 s after the stop (its fade), at once without fades
	constexpr bool Stopping(std::uint64_t a_stopEpoch, std::uint64_t a_epoch, long long a_sinceMs)
	{
		return a_stopEpoch != 0 && a_stopEpoch == a_epoch && a_sinceMs >= 0 && a_sinceMs < kStopWindowMs;
	}

	// The head items OStim VN took off go back on a moment after the end event, once OStim's loop thread is done with
	// the actors and its own redress has run. An actor who is in an OStim thread again by then keeps the record for
	// that scene's end: equipping into a running scene would put the helmet back on mid-scene.
	template <class Item, class InThread>
	std::pair<std::vector<Item>, std::vector<Item>> SettleHeadItems(std::vector<Item> a_items, InThread&& a_inThread)
	{
		std::vector<Item> now, keep;
		for (auto& item : a_items) (a_inThread(item) ? keep : now).push_back(std::move(item));
		return { std::move(now), std::move(keep) };
	}

	constexpr int kHeadGearSettleMs = 1500;   // OStim's close + its Papyrus redress take well under a second

	static_assert(!Stopping(0, 0, 0) && !Stopping(0, 3, 0) && Stopping(3, 3, 700) && !Stopping(3, 4, 700) && !Stopping(3, 3, kStopWindowMs));
}
