#pragma once

namespace OSV
{
	// The local web server (cpp-httplib), 127.0.0.1:<WebPort>: the page files, the portraits and /api/*.
	namespace Web
	{
		void        Start();        // kDataLoaded
		std::string Base();         // "http://127.0.0.1:<port>", or "" when off
		bool        OpenInBrowser(const std::string& a_path);   // the page at <base><path> in the player's default browser
	}
}
