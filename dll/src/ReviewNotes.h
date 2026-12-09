#pragma once

namespace OSV
{
	// The page's review notes (ReviewNotes.cpp; ReviewNotesEnabled is in Settings.cpp).
	bool ReviewNotesEnabled();
	bool ReviewNotesCall(const std::string& a_op, const json& a_args, json& a_data, std::string& a_err);
}
