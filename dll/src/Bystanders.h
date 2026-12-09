#pragma once

namespace OSV
{
	// Temporary AI orders for bystanders. Game thread only.
	namespace Bystanders
	{
		void Tick(const std::string& a_playingStory);
		void Release();
	}
}
