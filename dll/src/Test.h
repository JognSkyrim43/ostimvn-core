#pragma once

namespace OSV
{
	// Dev tests: the console command OSVTest starts a managed test scene (Test.cpp; the test script is tests/packs/ostimvn/osvdev-basic.json, ids "osvdev-...").
	namespace Test
	{
		void Register();   // kDataLoaded
		void PageResult(const json& a_args);
	}
}
