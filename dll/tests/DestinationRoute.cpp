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
	return 0;
}
