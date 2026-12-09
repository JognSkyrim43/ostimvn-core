// OStim NG's sex-toy thread start can crash any player scene start, toys or not.
// On each player thread start, ToyTable::reloadToys (SexToys/ToyTable.cpp:34-48) starts a detached std::thread
// that runs `new ToyThread(thread)`. Its constructor (SexToys/ToyThread.cpp:7-14) push_backs into the thread's
// listener vectors while OStim's 20 ms loop thread iterates loopListeners (Core/Thread.cpp:448). A reallocation
// leaves the loop calling an emptied std::function: std::bad_function_call, terminate, 0xC0000409.
// The global toy slot is enabled by default, so this runs even with no toy plugin installed.
//
// With no toy plugin, the ToyThread can never drive anything: ToyTable::toys is cleared at every reload and only
// a reload listener (a toy plugin) refills it, so its groups stay empty and every listener it registers is a no-op.
// Then we skip the constructor and free the allocation. With a toy plugin registered, OStim's code runs unchanged.
#include "PCH.h"
#include "ToyGuard.h"

#include <Windows.h>
#include <xbyak/xbyak.h>

namespace OSV::ToyGuard
{
	namespace
	{
		// OStim Standalone 7.5.2a (OStim.dll 7.5.2.1), the build Climax.cpp also pins. RVAs from its OStim.pdb.
		constexpr std::uint32_t kTimestamp = 0x6AF6CB29;
		constexpr std::uint32_t kImageSize = 0x884000;

		constexpr std::uint32_t kCtorRva = 0x362D30;          // Toys::ToyThread::ToyThread(Threading::Thread*)
		constexpr std::uint32_t kDeleteRva = 0x52F6B0;        // OStim's operator delete(void*, size_t)
		constexpr std::uint32_t kToyTableRva = 0x80F950;      // Util::Singleton<Toys::ToyTable>::getSingleton()::singleton
		constexpr std::size_t kToyThreadSize = 0x20;          // sizeof(Toys::ToyThread): Thread* + std::vector<ToyGroup>
		constexpr std::size_t kListenersBegin = 0x58;         // ToyTable::reloadListeners (std::vector) _Myfirst, _Mylast
		constexpr std::size_t kToysBegin = 0x80;              // ToyTable::toys (std::vector) _Myfirst, _Mylast

		// mov [rsp+18h],rbx; mov [rsp+8],rcx; push rbp; push rsi; push rdi; mov rbp,rsp: whole instructions, no
		// rip-relative operands, so they run unchanged from the trampoline. Then sub rsp,60h; mov rdi,rdx; mov rbx,rcx.
		constexpr std::array<std::uint8_t, 16> kPrologue{
			0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x4C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x48, 0x8B, 0xEC
		};
		constexpr std::array<std::uint8_t, 10> kBody{ 0x48, 0x83, 0xEC, 0x60, 0x48, 0x8B, 0xFA, 0x48, 0x8B, 0xD9 };

		struct Check
		{
			std::uint32_t rva;
			std::vector<std::uint8_t> bytes;
		};
		// The layout the skip reads, checked where OStim's own code uses it.
		const std::array kChecks{
			// reloadToys' worker (thread proc): mov rbx,[rcx]; mov rdi,[rbx+60h]; mov rbx,[rbx+58h] (reloadListeners)
			Check{ 0x361E12, { 0x48, 0x8B, 0x19, 0x48, 0x8B, 0x7B, 0x60, 0x48, 0x8B, 0x5B, 0x58 } },
			// ...then mov ecx,20h; call operator new; mov rdx,rbx; mov rcx,rax; call ToyThread::ToyThread
			Check{ 0x361E87, { 0xB9, 0x20, 0x00, 0x00, 0x00, 0xE8, 0x9F, 0xD9, 0x1C, 0x00, 0x48, 0x8B, 0xD3, 0x48, 0x8B, 0xC8, 0xE8, 0x94, 0x0E, 0x00, 0x00 } },
			// the lambda's operator() copy: the same allocation and constructor call
			Check{ 0x361647, { 0xB9, 0x20, 0x00, 0x00, 0x00, 0xE8, 0xDF, 0xE1, 0x1C, 0x00, 0x48, 0x89, 0x44, 0x24, 0x50, 0x48, 0x8B, 0xD3, 0x48, 0x8B, 0xC8, 0xE8, 0xCF, 0x16, 0x00, 0x00 } },
			// reloadToys: toys.clear() reads mov rbx,[rdi+80h]; mov rsi,[rdi+88h]
			Check{ 0x3614CA, { 0x48, 0x8B, 0x9F, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8B, 0xB7, 0x88, 0x00, 0x00, 0x00 } },
			// getSingleton: lea rax,[rip+...] = the ToyTable singleton at kToyTableRva
			Check{ 0x7D127, { 0x48, 0x8D, 0x05, 0x22, 0x28, 0x79, 0x00 } },
		};

		using CtorFn = void* (*)(void*, void*);
		using DeleteFn = void (*)(void*, std::size_t);

		const std::uint8_t* g_toyTable = nullptr;
		CtorFn g_original = nullptr;
		DeleteFn g_delete = nullptr;
		std::atomic<bool> g_loggedSkip{ false };

		bool Matches(const std::uint8_t* a_image)
		{
			const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(a_image);
			const auto pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(a_image + dos->e_lfanew);
			if (pe->FileHeader.TimeDateStamp != kTimestamp || pe->OptionalHeader.SizeOfImage != kImageSize) return false;
			if (std::memcmp(a_image + kCtorRva, kPrologue.data(), kPrologue.size()) ||
				std::memcmp(a_image + kCtorRva + kPrologue.size(), kBody.data(), kBody.size())) return false;
			for (const auto& check : kChecks) {
				if (std::memcmp(a_image + check.rva, check.bytes.data(), check.bytes.size())) return false;
			}
			return true;
		}

		bool Empty(std::size_t a_vector)
		{
			const auto first = *reinterpret_cast<void* const volatile*>(g_toyTable + a_vector);
			const auto last = *reinterpret_cast<void* const volatile*>(g_toyTable + a_vector + sizeof(void*));
			return first == last;
		}

		// Replaces `ToyThread::ToyThread(thread)`. Runs on reloadToys' detached worker after the reload listeners
		// have run, so toys holds whatever a toy plugin registered for this scene.
		void* Construct(void* a_self, void* a_thread) noexcept
		{
			if (!Empty(kListenersBegin) || !Empty(kToysBegin)) return g_original(a_self, a_thread);
			// The worker discards the pointer: nothing references the unconstructed object.
			g_delete(a_self, kToyThreadSize);
			if (!g_loggedSkip.exchange(true)) logger::info("toy start guard: skipped OStim's empty toy thread (no toy plugin); logged once");
			return a_self;
		}
	}

	void Install(void* a_ostim)
	{
		const auto image = static_cast<std::uint8_t*>(a_ostim);
		if (!Matches(image)) {
			logger::warn("toy start guard: not applied (unsupported OStim.dll build or changed toy code); OStim's toy start race stays");
			return;
		}

		constexpr std::size_t kCodeSize = 64;
		const auto code = VirtualAlloc(nullptr, kCodeSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (!code) {
			logger::warn("toy start guard: not applied (could not allocate code)");
			return;
		}
		// The original constructor: the copied prologue, then back into OStim after it.
		Xbyak::CodeGenerator stub(kCodeSize, code);
		Xbyak::Label target;
		for (const auto b : kPrologue) stub.db(b);
		stub.jmp(stub.ptr[stub.rip + target]);
		stub.L(target);
		stub.dq(reinterpret_cast<std::uintptr_t>(image + kCtorRva + kPrologue.size()));
		stub.ready();

		const auto entry = image + kCtorRva;
		DWORD protection;
		if (!VirtualProtect(code, kCodeSize, PAGE_EXECUTE_READ, &protection) ||
			!FlushInstructionCache(GetCurrentProcess(), code, stub.getSize()) ||
			!VirtualProtect(entry, kPrologue.size(), PAGE_EXECUTE_READWRITE, &protection)) {
			VirtualFree(code, 0, MEM_RELEASE);
			logger::warn("toy start guard: not applied (could not set code protection)");
			return;
		}
		g_toyTable = image + kToyTableRva;
		g_delete = reinterpret_cast<DeleteFn>(image + kDeleteRva);
		g_original = reinterpret_cast<CtorFn>(code);
		// jmp qword [rip] with the absolute address of Construct, then two int3 over the rest of mov rbp,rsp.
		std::array<std::uint8_t, kPrologue.size()> jump{ 0xFF, 0x25, 0, 0, 0, 0 };
		const auto detour = reinterpret_cast<std::uintptr_t>(&Construct);
		std::memcpy(jump.data() + 6, &detour, sizeof(detour));
		jump[14] = jump[15] = 0xCC;
		std::memcpy(entry, jump.data(), jump.size());
		FlushInstructionCache(GetCurrentProcess(), entry, jump.size());
		DWORD ignored;
		VirtualProtect(entry, kPrologue.size(), protection, &ignored);
		logger::info("toy start guard: applied on OStim 7.5.2a (no toy plugin: OStim's toy thread is skipped at scene start)");
	}
}
