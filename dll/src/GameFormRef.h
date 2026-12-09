#pragma once

#include "FormRef.h"

#include <type_traits>

namespace OSV
{
	// "<plugin>|<hex>" -> the loaded form (of type T), or null. FormRef.h parses; this looks it up in the game.
	template <class T = RE::TESForm>
	T* LookupFormRef(const std::string& a_ref)
	{
		const auto ref = ParseFormRef(a_ref);
		const auto dh = RE::TESDataHandler::GetSingleton();
		if (!ref || !dh) return nullptr;
		if constexpr (std::is_same_v<T, RE::TESForm>)
			return dh->LookupForm(ref->local, ref->plugin);
		else
			return dh->LookupForm<T>(ref->local, ref->plugin);
	}
}
