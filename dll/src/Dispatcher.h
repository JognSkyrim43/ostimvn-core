#pragma once

namespace OSV
{
	// Page calls: osv_call({id, op, args}) -> game thread -> Handle -> osv_reply.
	namespace Dispatcher
	{
		void Handle(const std::string& a_text);
	}
}
