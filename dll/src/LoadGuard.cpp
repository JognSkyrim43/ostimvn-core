// A guard for a game crash on loading a save, seen 3 times in playtest AB (2026-12-15, notes/AB-report.md):
// EXCEPTION_ACCESS_VIOLATION at SkyrimSE.exe+0290130 (1.6.1170, movss xmm0,[rcx+0x40]) on the render thread, while the
// load screen's MistMenu draws (ID 52308 -> 52727 -> NiCamera 106437 -> BSShaderAccumulator 106592 -> 107125 ->
// SceneGraph 36845, next to SceneGraph::GetNearClipValue 36844). 36845 calls the cell's far clip (ID 18952), which for an
// interior cell that inherits its far clip from its lighting template tail-jumps (jne) to the template's far-clip read at
// exe+0290130; +0x40 in a BGSLightingTemplate is data.clipDist (TESForm 0x20 + INTERIOR_DATA 0x20). Crash logs name that
// read 18301+0x20 only because it has no ID of its own: 18301 is another getter just before it. rcx was 0x000A1196
// every time: the form id of FarmLightingTemplate (Skyrim.esm), the template of the Hall of Attainment, where each
// crashing load began. The cell's LTMP slot (cell+0x138) still held the id read from the plugin, not yet turned into a
// pointer (InitItem), while the load screen asked it for the far clip: a race inside the game's own load, not something
// OStim VN writes. No OStim VN frame is on the stack.
//
// The guard sits on that one jump (18952+0x1F -> the template read) and only on this game build, after checking every
// byte of 18952 and of the read: a template "pointer" below 4 GiB that is the form id of a lighting template is replaced
// with that template (what InitItem puts there a moment later); anything else below 4 GiB that is not a template's address
// gets a zeroed stand-in, so the read returns 0 for that frame of the load screen instead of crashing. Real pointers pass
// through untouched (the jne is only taken for a non-null template). The first version (3104f0b) checked for a direct call
// 36845 -> 18301, which this build does not have, and never went in.
#include "LoadGuard.h"

namespace OSV::LoadGuard
{
	namespace
	{
		constexpr std::uint64_t kAboveIds = 0x1'0000'0000ull;   // form ids are 32 bits; Skyrim's heap lives above this
		constexpr std::uint64_t kCellFarClipId = 18952;

		// filled once on the main thread before the hook goes in, then only read (render thread): no lock
		std::vector<std::pair<std::uint32_t, RE::BGSLightingTemplate*>> g_byId;
		std::vector<std::uintptr_t>                                     g_addresses;

		alignas(16) std::array<std::uint8_t, 0x200> g_blank{};   // larger than a BGSLightingTemplate (0xA0)

		std::atomic<std::uint32_t> g_resolved{ 0 };
		std::atomic<std::uint32_t> g_blanked{ 0 };
		std::atomic<std::uint32_t> g_lastId{ 0 };

		using Read = float (*)(void*);
		Read g_read = nullptr;   // the game's template far-clip read (movss xmm0, [rcx+40h]; ret)

		// Kept free of calls and logging: it runs on the render thread inside the game's draw.
		void* Fix(std::uintptr_t a_value)
		{
			const auto id = static_cast<std::uint32_t>(a_value);
			const auto it = std::lower_bound(g_byId.begin(), g_byId.end(), id, [](const auto& e, std::uint32_t v) { return e.first < v; });
			if (it != g_byId.end() && it->first == id) {
				g_resolved.fetch_add(1, std::memory_order_relaxed);
				g_lastId.store(id, std::memory_order_relaxed);
				return it->second;
			}
			if (std::binary_search(g_addresses.begin(), g_addresses.end(), a_value)) return reinterpret_cast<void*>(a_value);
			g_blanked.fetch_add(1, std::memory_order_relaxed);
			g_lastId.store(id, std::memory_order_relaxed);
			return g_blank.data();
		}

		// Reached by the cell far clip's jne in place of the read: rcx is the template, the return address is the far
		// clip's caller (a tail jump), so this returns the float to it like the read would.
		float Thunk(void* a_template)
		{
			const auto value = reinterpret_cast<std::uintptr_t>(a_template);
			if (value != 0 && value < kAboveIds) a_template = Fix(value);
			return g_read(a_template);
		}

		std::string Hex(std::uintptr_t a_at, std::size_t a_count)
		{
			std::string out;
			for (std::size_t i = 0; i < a_count; ++i) out += fmt::format("{:02X}", reinterpret_cast<const std::uint8_t*>(a_at)[i]);
			return out;
		}
	}

	void Install()
	{
		if (!REL::Module::IsAE() || REL::Module::get().version() != REL::Version(1, 6, 1170, 0)) {
			logger::info("load guard: not used (written for Skyrim 1.6.1170 only)");
			return;
		}
		const auto fn = REL::ID(kCellFarClipId).address();
		const auto target = FarClipJumpTarget(reinterpret_cast<const std::uint8_t*>(fn), fn);
		if (!target || std::memcmp(reinterpret_cast<const void*>(*target), kTemplateFarClip.data(), kTemplateFarClip.size()) != 0) {
			logger::warn("load guard: not installed: the cell far clip (ID {}) is not as expected ({}{})", kCellFarClipId, Hex(fn, kCellFarClip.size()),
				target ? fmt::format("; its jump goes to SkyrimSE.exe+{:07X}: {}", *target - REL::Module::get().base(), Hex(*target, kTemplateFarClip.size())) : std::string());
			return;
		}
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data) return;
		for (const auto form : data->GetFormArray<RE::BGSLightingTemplate>()) {
			if (!form) continue;
			g_byId.emplace_back(form->GetFormID(), form);
			g_addresses.push_back(reinterpret_cast<std::uintptr_t>(form));
		}
		std::ranges::sort(g_byId, {}, &decltype(g_byId)::value_type::first);
		std::ranges::sort(g_addresses);

		// the jne keeps its condition; only its rel32 moves to a stub (jmp [rip+0]; dq Thunk) in the trampoline, which
		// SKSE allocates near the game so the stub is in rel32 reach
		const auto jneRel = fn + kFarClipJne + 2;
		const auto stub = static_cast<std::uint8_t*>(SKSE::GetTrampoline().allocate(14));
		const auto thunk = reinterpret_cast<std::uintptr_t>(&Thunk);
		stub[0] = 0xFF;
		stub[1] = 0x25;
		std::memset(stub + 2, 0, 4);
		std::memcpy(stub + 6, &thunk, sizeof(thunk));
		const auto disp = reinterpret_cast<std::intptr_t>(stub) - static_cast<std::intptr_t>(jneRel + 4);
		if (disp < std::numeric_limits<std::int32_t>::min() || disp > std::numeric_limits<std::int32_t>::max()) {
			logger::warn("load guard: not installed: the trampoline is out of the jump's reach");
			return;
		}
		g_read = reinterpret_cast<Read>(*target);
		const auto rel = static_cast<std::int32_t>(disp);
		std::array<std::uint8_t, 4> old{};
		std::memcpy(old.data(), reinterpret_cast<const void*>(jneRel), old.size());
		if (!REL::safe_write(jneRel, &rel, sizeof(rel), old.data(), old.size())) {
			logger::warn("load guard: not installed: the jump could not be written");
			return;
		}
		logger::info("load guard: on ({} lighting templates): the cell far clip's jump to the template read (SkyrimSE.exe+{:07X}) goes through the guard",
			g_byId.size(), *target - REL::Module::get().base());
	}

	void Report()
	{
		const auto resolved = g_resolved.exchange(0);
		const auto blanked = g_blanked.exchange(0);
		if (!resolved && !blanked) return;
		const auto id = g_lastId.load();
		const auto form = RE::TESForm::LookupByID(id);
		const char* name = form ? form->GetFormEditorID() : nullptr;
		logger::warn("load guard: the load screen read {} interior lighting template(s) that were still a form id ({} put right, {} "
					 "given a blank; last {:08X}{}); the game would have crashed here (SkyrimSE.exe+0290130)",
			resolved + blanked, resolved, blanked, id, name && *name ? fmt::format(" {}", name) : std::string());
	}
}
