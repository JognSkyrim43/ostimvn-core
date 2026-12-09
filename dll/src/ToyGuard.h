#pragma once

namespace OSV::ToyGuard
{
	// kPostLoad, before OStim's ToyTable exists. Patches only OStim.dll 7.5.2.1 (timestamp 6AF6CB29).
	void Install(void* a_ostim);
}
