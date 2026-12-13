// The camera re-frame (Camera.cpp) cuts only when the pose class changes: a wrong class either cuts on every move or
// never on standing -> lying. The order matters: a scene where one actor lies and the other kneels is lying.
#include "PoseClass.h"

#include <cstdio>

int main()
{
	using OSV::PoseClass::Of;
	using OSV::PoseClass::Pose;
	int failed = 0;
	const auto expect = [&](bool a_ok, const char* a_what) {
		if (!a_ok) {
			std::printf("FAIL: %s\n", a_what);
			++failed;
		}
	};
	expect(Of({ { "standing" }, { "standing", "dominant" } }) == Pose::Standing, "both standing");
	expect(Of({ { "kneeling" }, { "standing" } }) == Pose::Low, "one kneels in front of one standing");
	expect(Of({ { "lyingback" }, { "kneeling" } }) == Pose::Lying, "lying beats kneeling");
	expect(Of({ { "allfours" }, { "kneeling" } }) == Pose::Low, "all fours is low");
	expect(Of({ { "suspended" }, { "standing" } }) == Pose::Standing, "lifted is standing");
	expect(Of({ {}, { "dominant" } }) == Pose::Unknown, "no pose tags");
	return failed ? 1 : 0;
}
