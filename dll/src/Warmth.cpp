// Warmth during scenes (SceneWarmth). Survival mods make the player colder over time outdoors, faster without
// clothes, so an undressed outdoor scene ends in "freezing". While OStim VN's scene runs, the player's cold is kept
// where it was when the scene began; warming up (a fire, an inn) still counts and becomes the new level.
//
// Survival Mode (Creation Club, ccQDRSSE001-SurvivalMode.esl) keeps the player's cold in the global
// Survival_ColdNeedValue (0x81B; higher = colder). Survival Mode Improved - SKSE (SurvivalModeImproved.dll, which
// Starfrost builds on) computes it in its DLL and writes the same global, so it is lowered through its own API
// (SurvivalModeImprovedApi.RestoreColdLevel), which keeps its stage and widget in step. Plain Survival Mode reads the
// global on each update, so it is set back directly. No record of either mod is changed; nothing happens without
// them. Only the player has a cold value in these mods (NPCs never freeze), so the scene's NPCs need nothing.
// Frostfall and SunHelm keep their own values and are not covered.
#include "Settings.h"
#include "Warmth.h"

namespace OSV::Warmth
{
	namespace
	{
		constexpr RE::FormID kColdNeed = 0x81B;   // Survival_ColdNeedValue
		constexpr const char* kSurvival = "ccQDRSSE001-SurvivalMode.esl";
		constexpr float kSlack = 0.5f;            // a rise smaller than this is left (rounding between the mods' updates)

		RE::TESGlobal* g_cold = nullptr;   // resolved at Begin (game thread)
		bool  g_on = false;
		float g_level = 0.0f;              // the cold the scene keeps
		float g_held = 0.0f;               // how much cold was taken back this scene (the log)
		bool  g_smi = false;

		RE::TESGlobal* ColdGlobal()
		{
			const auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh || !dh->LookupLoadedLightModByName(kSurvival)) return nullptr;
			const auto form = dh->LookupForm(kColdNeed, kSurvival);
			return form ? form->As<RE::TESGlobal>() : nullptr;
		}
	}

	void Begin()
	{
		g_on = false;
		g_held = 0.0f;
		if (!GetSettings().sceneWarmth) return;
		g_cold = ColdGlobal();
		if (!g_cold) return;
		g_smi = GetModuleHandleW(L"SurvivalModeImproved.dll") != nullptr;
		g_level = g_cold->value;
		g_on = true;
		logger::info("warmth: the scene keeps the player's cold at {:.1f} (Survival Mode{})", g_level, g_smi ? " Improved" : "");
	}

	void Tick()
	{
		if (!g_on || !g_cold) return;
		if (!GetSettings().sceneWarmth) {
			End();
			return;
		}
		const float now = g_cold->value;
		if (now < g_level) {   // warmed up meanwhile: that counts
			g_level = now;
			return;
		}
		const float rise = now - g_level;
		if (rise < kSlack) return;
		g_held += rise;
		if (g_smi) {
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			auto args = RE::MakeFunctionArguments(static_cast<float>(rise));
			if (vm && vm->DispatchStaticCall("SurvivalModeImprovedApi", "RestoreColdLevel", args, none)) return;
			logger::warn("warmth: SurvivalModeImprovedApi.RestoreColdLevel could not be called; the global is set back instead");
			g_smi = false;
		}
		g_cold->value = g_level;
	}

	void End()
	{
		if (!g_on) return;
		g_on = false;
		logger::info("warmth: scene over; {:.1f} cold kept off (now {:.1f})", g_held, g_cold ? g_cold->value : 0.0f);
	}
}
