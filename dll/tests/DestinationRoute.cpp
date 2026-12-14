#include "DestinationRoute.h"

int main()
{
	using namespace OSV;
	// GetFormID() of a light-plugin ref (FE slot) as Papyrus stores it: a negative int; it must come back as the id
	if (FormIdOfFlag(-28809168) != 0xFE486830u) return 1;
	if (FormIdOfFlag(static_cast<std::int32_t>(0xFE000800u)) != 0xFE000800u) return 2;
	if (FormIdOfFlag(0x0A012345) != 0x0A012345u) return 3;
	if (FormIdOfFlag(-1) != 0xFFFFFFFFu) return 4;

	// a story mod's subclass counts as the destination type, in any letter case; an unrelated script does not
	if (!ExtendsScript({ "GO_QuietHour", "OStimVN_Destination", "ObjectReference" }, "OStimVN_Destination")) return 5;
	if (!ExtendsScript({ "go_quiethour", "ostimvn_destination" }, "OStimVN_Destination")) return 6;
	if (ExtendsScript({ "GO_QuietHourMarker", "ObjectReference" }, "OStimVN_Destination")) return 7;
	if (ExtendsScript({ "OStimVN_DestinationX" }, "OStimVN_Destination")) return 8;

	// a failing destination logs once; the booking firing again is skipped until the flag changes or a load clears it
	DestinationBackoff b;
	if (!b.ShouldTry("s", -28809168)) return 9;
	if (!b.Failed("s", -28809168)) return 10;
	if (b.ShouldTry("s", -28809168) || b.Failed("s", -28809168)) return 11;
	if (!b.ShouldTry("other", -28809168)) return 12;
	if (!b.ShouldTry("s", 0x0A000801)) return 13;   // the mod moved its controller: try the new one
	if (!b.Failed("s", 0x0A000801)) return 14;
	b.Clear();
	if (!b.ShouldTry("s", 0x0A000801)) return 15;

	// R recheck F4: a booked visit's player thread is id 0 before OStim registers it (dialogue close + fade, ~2 s);
	// the visit must not read that as "ended". It does end when the thread ends, the start is dropped or waits too long.
	using std::chrono::seconds;
	using T = DestinationThread;
	if (DestinationThreadState(0, false, true, seconds(2)) != T::kStarting) return 16;
	if (DestinationThreadState(0, true, false, seconds(2)) != T::kRunning) return 17;
	if (DestinationThreadState(0, false, false, seconds(2)) != T::kEnded) return 18;   // ran and ended, or never bound
	if (DestinationThreadState(0, false, true, kThreadStartWait) != T::kEnded) return 19;   // OStim dropped the start
	if (DestinationThreadState(-1, false, true, seconds(1)) != T::kEnded) return 20;
	if (DestinationThreadState(4, false, true, seconds(1)) != T::kEnded) return 21;   // an NPC thread that ended
	// P bug 1: a beat's migration stops thread 0 and builds it again ~0.5 s later; the story still plays in between
	if (DestinationThreadState(0, false, false, seconds(0), true, std::chrono::milliseconds(400)) != T::kRunning) return 25;
	if (DestinationThreadState(0, false, false, seconds(0), true, kThreadRebuildWait) != T::kEnded) return 26;   // never came back
	if (DestinationThreadState(-1, false, false, seconds(0), true, seconds(0)) != T::kEnded) return 27;

	// R2 bug B: a booked story whose chair or bed is at its destination was refused where the booking fired (no-Chair).
	// It checks all but furniture before the travel; stories without a destination and watch stories check it all.
	if (SourceCheck(-28809168, false) != "CheckScriptGame") return 22;
	if (SourceCheck(0, false) != "CheckScript") return 23;
	if (SourceCheck(-28809168, true) != "CheckScript") return 24;
	return 0;
}
