#pragma once
// Quest starts routed to an OStimVN_Destination (docs/api.md, "Destinations"): the pure parts, unit-tested in
// dll/tests/DestinationRoute.cpp. QuestStarts.cpp does the game side.
//
// - The flag osv.destination.<story> holds the reference's runtime form id as Papyrus wrote it: a signed int, so a
//   light-plugin reference (0xFE486830) reads back negative (-28809168). FormIdOfFlag turns it back into the id.
// - A story mod attaches its own subclass (GO_QuietHour extends OStimVN_Destination). The VM finds a bound object
//   only by its exact script name, so a Papyrus cast of the form to the parent type answers None; the DLL walks the
//   attached scripts and their parents instead (ExtendsScript, Papyrus names are case-insensitive).
// - A destination that can't be used is logged once and the story is not started again until the flag changes or a
//   save loads (DestinationBackoff), so a booking that fires every few seconds doesn't spam the log.
// - A controller asks OStimVN.ThreadState whether its story still plays (DestinationThreadState).
// - A story that travels first leaves its furniture requirement to the destination (SourceCheck): the chair or bed is
//   there, not where the booking fires, and a controller may enable it only on arrival. A refusal there is logged once
//   and backs off like a broken controller, so the booking doesn't send the player back and forth.

#include <cctype>
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace OSV
{
	inline std::uint32_t FormIdOfFlag(std::int32_t a_flag) { return static_cast<std::uint32_t>(a_flag); }

	inline bool SameScriptName(std::string_view a, std::string_view b)
	{
		if (a.size() != b.size()) return false;
		for (std::size_t i = 0; i < a.size(); ++i)
			if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
		return true;
	}

	// a_chain: an attached script's type and its parents, most derived first
	inline bool ExtendsScript(const std::vector<std::string>& a_chain, std::string_view a_type)
	{
		for (const auto& n : a_chain)
			if (SameScriptName(n, a_type)) return true;
		return false;
	}

	// OStimVN.ThreadState: whether a destination's story still plays. OStim answers a player start with thread id 0 at
	// once but registers the thread only after the cast is out of dialogue and its fade is over, seconds later; until
	// then OThread.IsRunning(0) is false. A controller that read that as "the story ended" left the visit while OStim was
	// still starting it (it sent the cast home, or stopped the thread as soon as it ran). While OStim VN's own start
	// request for that thread waits (this load, at most kThreadStartWait), the thread counts as starting.
	enum class DestinationThread : int { kEnded = -1, kStarting = 0, kRunning = 1 };
	inline constexpr std::chrono::seconds kThreadStartWait{ 30 };

	// a_running: OStim has the thread. a_requestWaits: OStim VN's start request waits for OStim's thread (read BEFORE
	// a_running: the bind clears it once OStim has the thread). a_waited: since that request was made.
	// a_rebuilding: OStim VN migrates or rebuilds this very thread for the story (a beat's positions: OStim stops the old
	// thread and builds the new one after its migration delay; IsThreadValid is false in between), for a_rebuildFor.
	// The story still plays (P bug 1: Quiet Hour read the gap as "over" and ended 03b, 07 and 15 early). A rebuild that
	// never calls back stops counting after kThreadRebuildWait.
	inline constexpr std::chrono::seconds kThreadRebuildWait{ 10 };
	inline DestinationThread DestinationThreadState(std::int32_t a_thread, bool a_running, bool a_requestWaits,
		std::chrono::steady_clock::duration a_waited, bool a_rebuilding = false,
		std::chrono::steady_clock::duration a_rebuildFor = {})
	{
		if (a_thread < 0) return DestinationThread::kEnded;
		if (a_running) return DestinationThread::kRunning;
		if (a_rebuilding && a_rebuildFor < kThreadRebuildWait) return DestinationThread::kRunning;
		// only a player thread is registered late (OStim's player thread id is 0); an NPC thread runs when its id is given
		if (a_thread == 0 && a_requestWaits && a_waited < kThreadStartWait) return DestinationThread::kStarting;
		return DestinationThread::kEnded;
	}

	// The OStimVN check a quest start runs before it plays the story: CheckScript (every requirement, furniture near the
	// cast included) or, for a story routed to a destination controller (a_destinationFlag != 0; watch stories can't
	// travel), CheckScriptGame (all but furniture). StartAtDestination runs the full check after the travel.
	inline std::string_view SourceCheck(std::int32_t a_destinationFlag, bool a_watch)
	{
		return a_destinationFlag != 0 && !a_watch ? "CheckScriptGame" : "CheckScript";
	}

	class DestinationBackoff
	{
	public:
		// false: this story's destination (this flag value) already failed; skip without a new log line
		bool ShouldTry(const std::string& a_story, std::int32_t a_flag) const
		{
			const auto it = _failed.find(a_story);
			return it == _failed.end() || it->second != a_flag;
		}
		// true the first time this story fails with this flag value (log it), false on a repeat
		bool Failed(const std::string& a_story, std::int32_t a_flag)
		{
			const auto [it, added] = _failed.try_emplace(a_story, a_flag);
			if (added) return true;
			if (it->second == a_flag) return false;
			it->second = a_flag;
			return true;
		}
		void Clear() { _failed.clear(); }

	private:
		std::map<std::string, std::int32_t> _failed;
	};
}
