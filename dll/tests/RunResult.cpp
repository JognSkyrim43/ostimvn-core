#include "RunResult.h"
#include "ReplayCast.h"
#include "StoryLifetime.h"
#include "QuestEventQueue.h"

#include <iostream>
#include <optional>

int main()
{
	using namespace OSV::RunResult;
	using nlohmann::json;
	struct Actor
	{
		int cell = 1, world = 0;
		bool loaded = true, enabled = true, alive = true, inCombat = false;
		float distance = 50.0f;

		bool Get3D() const { return loaded; }
		bool IsDisabled() const { return !enabled; }
		bool IsDead() const { return !alive; }
		bool IsInCombat() const { return inCombat; }
		int GetParentCell() const { return cell; }
		int GetWorldspace() const { return world; }
		float GetDistance(const Actor*) const { return distance; }
	};
	Actor player, partner;
	if (!OSV::ReplayActorPresent(&partner, &player)) {
		std::cerr << "replay refused a loaded partner in the same interior\n";
		return 1;
	}
	for (Actor absent : { Actor{ .cell = 2 }, Actor{ .world = 1 }, Actor{ .loaded = false },
			 Actor{ .enabled = false }, Actor{ .distance = 2000.0f }, Actor{ .alive = false }, Actor{ .inCombat = true } }) {
		if (OSV::ReplayActorPresent(&absent, &player)) {
			std::cerr << "replay accepted a cast member who cannot be present in the scene\n";
			return 1;
		}
	}

	player.world = 1;
	Actor adjacent{ .cell = 2, .world = 1 };
	Actor elsewhere{ .cell = 2, .world = 2 }, missingCell{ .cell = 0, .world = 1 };
	Actor tooFar{ .cell = 2, .world = 1, .distance = 2000.0f };
	if (!OSV::ReplayActorPresent(&adjacent, &player) || OSV::ReplayActorPresent(&elsewhere, &player) ||
		OSV::ReplayActorPresent(&missingCell, &player) || OSV::ReplayActorPresent(&tooFar, &player)) {
		std::cerr << "replay mishandled actors across exterior cell borders\n";
		return 1;
	}

	// OStim's new-thread builder returns no result for actors owned by the current thread.
	bool builderCalled = false;
	const auto busyCast = [&]() -> std::optional<bool> { builderCalled = true; return std::nullopt; };
	if (!OSV::OpeningCandidateFits(true, true, busyCast) || OSV::OpeningCandidateFits(true, false, busyCast) || builderCalled) {
		std::cerr << "replay tried to build a new thread or accepted a different slot order\n";
		return 1;
	}

	Sequence sequence;
	const auto first = sequence.Next("process-a");
	const auto second = sequence.Next("process-a");
	sequence.Restore(1);   // loading an older save cannot reuse the outgoing run
	const auto third = sequence.Next("process-a");
	Sequence restarted;
	restarted.Restore(sequence.Last());
	if (first != "process-a-1" || second != "process-a-2" || third != "process-a-3" ||
		restarted.Next("process-b") != "process-b-4") {
		std::cerr << "run sequence reused an ID or lost the co-save counter\n";
		return 1;
	}

	DroppedRuns dropped;
	dropped.Capture(first, "played-version");
	dropped.Capture(first, "the same run tracked by both quest and scene");
	dropped.Capture(second, "pending-story");
	dropped.Capture({}, "already ended");
	dropped.Capture(third, {});
	const auto outgoing = dropped.Take();
	if (outgoing.size() != 2 || outgoing.at(first) != "played-version" ||
		outgoing.at(second) != "pending-story" || !dropped.Take().empty()) {
		std::cerr << "load retirement lost or repeated a run\n";
		return 1;
	}
	const auto lifecycle = Identity(first, outgoing.at(first)).dump();
	if (ReadInfo(lifecycle, "run") != first || ReadInfo(lifecycle, "script") != "played-version") {
		std::cerr << "lifecycle payload lost the run or version\n";
		return 1;
	}

	const auto flags = Flags(json::parse(R"({"resultFlags":{"command":300,"retry":-2147483648,"bad":"+1","overflow":2147483648,"huge":18446744073709551615,"Duplicate":1,"duplicate":2}})"));
	const auto older = json{ { "run", "1" }, { "flags", flags } }.dump();
	const auto newer = json{ { "run", "2" }, { "flags", { { "command", 560 } } } }.dump();
	if (flags.size() != 2 || ReadInfo(older, "RUN") != "1" || ReadInfo(newer, "run") != "2" ||
		ReadFlag(newer, "Command", 0) != 560 || ReadFlag(older, "COMMAND", 0) != 300 ||
		ReadFlag(older, "retry", 0) != -2147483647 - 1 || ReadFlag(older, "absent", -1) != -1 ||
		ReadFlag("invalid", "command", -1) != -1 || !ReadInfo("invalid", "run").empty()) {
		std::cerr << "run result payload or fallback mismatch\n";
		return 1;
	}

	std::atomic<std::uint64_t> playback{ 0 };
	OSV::StoryLifetime life;
	const std::string story = "same-story";
	auto generation = OSV::AdvanceThreadBoundary(playback);
	const auto start = [&] { return OSV::SetThreadPlaying(playback, generation, true); };
	const auto stop = [&] { return OSV::SetThreadPlaying(playback, generation, false); };
	if (!life.Begin(10, story, start)) return 1;
	OSV::AdvanceThreadBoundary(playback);   // real OStim callback, before its game-thread end task
	if (life.EndFromPage(10, story, stop) || life.EndFromThread(10) != story ||
	    !life.EndFromThread(10).empty() || life.EndFromPage(10, story, stop)) {
		std::cerr << "a page completion after the callback was accepted, or native retirement was not exactly once\n";
		return 1;
	}
	generation = OSV::AdvanceThreadBoundary(playback);
	if (!life.Begin(12, story, start) || life.EndFromPage(10, story, stop) ||
	    !life.EndFromThread(10).empty() || life.Playing(12) != story ||
	    !life.EndFromPage(12, story, stop)) {
		std::cerr << "an old interruption retired a newer run of the same story\n";
		return 1;
	}
	OSV::AdvanceThreadBoundary(playback);
	if (!life.EndFromThread(12).empty()) {
		std::cerr << "the native thread end repeated a valid page completion\n";
		return 1;
	}

	OSV::QuestLaunch launch{ "21", "story-group" };
	if (launch.FailureScript({}) != "story-group" || launch.CanStart("21", "story-group") || launch.Select("20", "old-version") ||
	    !launch.Select("21", "story-version-ff") || launch.Select("21", "second-version") ||
	    launch.FailureScript({}) != "story-version-ff" ||
	    launch.FailureScript("metadata-version") != "metadata-version") {
		std::cerr << "a failed quest launch lost the concrete version or accepted another launch's selection\n";
		return 1;
	}
	// Builder creation and opening-scene failure never call SetPendingScript. Selection
	// alone must supply the version to the failure callback.
	OSV::QuestLaunch earlyFailure{ "22", "story-group" };
	if (!earlyFailure.Select("22", "story-version-ff") || earlyFailure.FailureScript({}) != "story-version-ff" ||
	    !earlyFailure.CanStart("22", "story-version-ff") || earlyFailure.CanStart("22", "story-group") ||
	    earlyFailure.CanStart("21", "story-version-ff")) {
		std::cerr << "an early launch failure lost its choice or allowed an unselected start\n";
		return 1;
	}

	OSV::QuestEventQueue queue;
	queue.SetLoading(false);
	const auto checking = *queue.Capture();
	int menus = 0, launches = 0;
	const auto continueCheck = [&](std::uint64_t generation, bool menu) {
		if (!queue.Accept(generation)) return;
		if (menu) ++menus;
		else ++launches;
	};
	queue.SetLoading(true);
	continueCheck(checking, false);
	queue.SetLoading(false);
	continueCheck(checking, true);
	continueCheck(checking, false);
	const auto current = *queue.Capture();
	continueCheck(current, true);
	continueCheck(current, false);
	if (menus != 1 || launches != 1) {
		std::cerr << "a successful pre-load story check opened a menu or created a run in another save\n";
		return 1;
	}
}
