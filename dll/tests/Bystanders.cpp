#include "BystanderPolicy.h"

using namespace OSV::Bystanders;

int main()
{
	if (!Protection{}.Eligible()) return 1;
	if (Protection{ .cast = true }.Eligible() ||
		Protection{ .follower = true }.Eligible() ||
		Protection{ .spectator = true }.Eligible() ||
		Protection{ .currentSpeaker = true }.Eligible() ||
		Protection{ .sceneOrAlias = true }.Eligible() ||
		Protection{ .essentialOrProtected = true }.Eligible() ||
		Protection{ .child = true }.Eligible() ||
		Protection{ .guard = true }.Eligible() ||
		Protection{ .horseOrCreature = true }.Eligible() ||
		Protection{ .combatOrHostile = true }.Eligible()) return 2;
	if (!AudienceRole("onlooker") || !AudienceRole("bystanders") ||
		!AudienceRole("watcher2") || !AudienceRole("spectator_guard") ||
		!AudienceRole("audience") || AudienceRole("watcherfriend") || AudienceRole("partner")) return 3;

	Session orders;
	orders.Start(false, false);
	if (orders.Active()) return 4;
	orders.Start(true, true);
	if (orders.Active()) return 5;
	orders.Start(true, false);
	if (!orders.Continue(true, false, false)) return 6;
	if (orders.Continue(true, true, false) || orders.Continue(true, false, false)) return 7;
	orders.Start(true, false);
	if (orders.Continue(true, false, true)) return 8;
	orders.Start(true, false);
	if (orders.Continue(false, false, false)) return 9;
	// The same release operation runs on completion, interruption and both sides of a game load.
	orders.Start(true, false);
	orders.End();
	orders.End();
	if (orders.Active() || orders.Continue(true, false, false)) return 10;
	orders.Start(true, false);
	if (!orders.Active()) return 11;
}
