// The rendered frame's depth at a few screen points: see Depth.h. The math is FrameCheck.h (unit-tested).
#include "Depth.h"
#include "FrameCheck.h"

namespace OSV::Depth
{
	namespace
	{
		namespace W = REX::W32;

		// how the buffer's values become distances: the frustum's planes, standard or reversed, or the game's projection
		// fitted on two points along the view axis (FrameCheck::FitDepth, from the caller)
		enum class Mode { Unknown, Standard, Reversed, Fitted, Off };
		const char* Name(Mode a_m) { return a_m == Mode::Standard ? "standard" : a_m == Mode::Reversed ? "reversed" : "the game's projection"; }
		Mode g_mode = Mode::Unknown;
		int  g_misses = 0;                 // reads with points on the actors, none at its own distance, before one was
		constexpr int kMaxMisses = 6;      // ... this many: the buffer isn't the one the game draws into here, reads stop
		constexpr int kPollMs = 15;        // the copy is looked at every kPollMs ...
		constexpr int kMaxPolls = 20;      // ... until it is ready, at most this often (then this read gives nothing)
		constexpr W::HRESULT kStillDrawing = static_cast<W::HRESULT>(0x887A000Au);   // DXGI_ERROR_WAS_STILL_DRAWING

		W::ID3D11Texture2D*     g_staging = nullptr;
		W::D3D11_TEXTURE2D_DESC g_desc{};
		bool                 g_inFlight = false;
		bool                 g_freeWanted = false;
		int                  g_polls = 0;

		struct Request
		{
			std::vector<Probe>       probes;
			std::vector<std::size_t> anchors;
			Then                     then;
			float                    nearZ = 0, farZ = 0;
			std::optional<FrameCheck::DepthFit> fit;

			std::optional<float> Linear(float a_d, Mode a_m) const
			{
				if (a_m == Mode::Fitted) return fit ? FrameCheck::LinearDepth(a_d, *fit) : std::nullopt;
				return FrameCheck::LinearDepth(a_d, nearZ, farZ, a_m == Mode::Reversed);
			}
			int Anchors(const std::vector<float>& a_raw, Mode a_m) const
			{
				std::vector<std::optional<float>> lin;
				std::vector<float>                expect;
				for (const auto i : anchors)
					if (i < a_raw.size()) {
						lin.push_back(Linear(a_raw[i], a_m));
						expect.push_back(probes[i].expect);
					}
				return FrameCheck::AnchorsMatching(lin, expect);
			}
		};
		std::vector<Request> g_waiting;   // the read on the copy in flight

		void Later(int a_ms, std::function<void()> a_fn)
		{
			std::thread([a_ms, fn = std::move(a_fn)]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
				SKSE::GetTaskInterface()->AddTask(fn);
			}).detach();
		}

		void TurnOff(const std::string& a_why)
		{
			if (g_mode == Mode::Off) return;
			g_mode = Mode::Off;
			logger::warn("camera: depth: {}; the framing checks use the line tests only", a_why);
		}

		void FreeStaging()
		{
			if (g_staging) g_staging->Release();
			g_staging = nullptr;
			g_desc = {};
			g_freeWanted = false;
		}

		// the staging format for a depth format (a typed depth format can't be a staging texture's; its typeless group can)
		std::optional<W::DXGI_FORMAT> StagingFormat(W::DXGI_FORMAT a_f)
		{
			switch (a_f) {
			case W::DXGI_FORMAT_R24G8_TYPELESS:
			case W::DXGI_FORMAT_D24_UNORM_S8_UINT: return W::DXGI_FORMAT_R24G8_TYPELESS;
			case W::DXGI_FORMAT_R32G8X24_TYPELESS:
			case W::DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return W::DXGI_FORMAT_R32G8X24_TYPELESS;
			case W::DXGI_FORMAT_R32_TYPELESS:
			case W::DXGI_FORMAT_D32_FLOAT: return W::DXGI_FORMAT_R32_TYPELESS;
			case W::DXGI_FORMAT_R16_TYPELESS:
			case W::DXGI_FORMAT_D16_UNORM: return W::DXGI_FORMAT_R16_TYPELESS;
			default: return std::nullopt;
			}
		}

		// the depth (0..1) in one texel of the mapped copy
		float RawAt(const W::D3D11_MAPPED_SUBRESOURCE& a_m, std::uint32_t a_x, std::uint32_t a_y)
		{
			const auto row = static_cast<const std::byte*>(a_m.data) + static_cast<std::size_t>(a_y) * a_m.rowPitch;
			switch (g_desc.format) {
			case W::DXGI_FORMAT_R24G8_TYPELESS: {
				std::uint32_t v = 0;
				std::memcpy(&v, row + a_x * 4u, 4);
				return static_cast<float>(v & 0xFFFFFFu) / 16777215.0f;
			}
			case W::DXGI_FORMAT_R32G8X24_TYPELESS: {
				float v = 0;
				std::memcpy(&v, row + a_x * 8u, 4);
				return v;
			}
			case W::DXGI_FORMAT_R32_TYPELESS: {
				float v = 0;
				std::memcpy(&v, row + a_x * 4u, 4);
				return v;
			}
			default: {
				std::uint16_t v = 0;
				std::memcpy(&v, row + a_x * 2u, 2);
				return static_cast<float>(v) / 65535.0f;
			}
			}
		}

		// the main depth buffer copied into g_staging (made or remade to match it); false: nothing copied
		bool Copy()
		{
			const auto r = RE::BSGraphics::Renderer::GetSingleton();
			if (!r) return false;
			auto&      data = r->GetRuntimeData();
			const auto ctx = data.context;
			const auto dev = data.forwarder;
			const auto src = r->GetDepthStencilData().depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN].texture;
			if (!ctx || !dev || !src) return false;
			W::D3D11_TEXTURE2D_DESC d{};
			src->GetDesc(&d);
			if (d.sampleDesc.count > 1) {
				TurnOff(fmt::format("the depth buffer is multisampled ({}x)", d.sampleDesc.count));
				return false;
			}
			const auto format = StagingFormat(d.format);
			if (!format) {
				TurnOff(fmt::format("the depth buffer's format ({}) isn't one read here", static_cast<int>(d.format)));
				return false;
			}
			if (!g_staging || d.width != g_desc.width || d.height != g_desc.height || *format != g_desc.format || d.mipLevels != g_desc.mipLevels ||
				d.arraySize != g_desc.arraySize) {
				FreeStaging();
				auto s = d;
				s.format = *format;
				s.usage = W::D3D11_USAGE_STAGING;
				s.bindFlags = 0;
				s.cpuAccessFlags = W::D3D11_CPU_ACCESS_READ;
				s.miscFlags = 0;
				if (dev->CreateTexture2D(&s, nullptr, &g_staging) < 0 || !g_staging) {
					g_staging = nullptr;
					TurnOff("a copy of the depth buffer could not be made");
					return false;
				}
				g_desc = s;
			}
			ctx->CopyResource(g_staging, src);
			return true;
		}

		// one read's raw values to linear depths, once the buffer is known to read right
		void Answer(Request& a_req, const std::vector<float>& a_raw)
		{
			if (g_mode == Mode::Off) return a_req.then(std::nullopt);
			if (g_mode == Mode::Unknown) {
				Mode best = Mode::Unknown;
				int  bestN = 0;
				for (const auto m : { Mode::Standard, Mode::Reversed, Mode::Fitted })
					if (const int n = a_req.Anchors(a_raw, m); n > bestN) {
						best = m;
						bestN = n;
					}
				if (best == Mode::Unknown) {
					if (!a_req.anchors.empty() && ++g_misses >= kMaxMisses)
						TurnOff(fmt::format("in {} reads no point on the actors was at its own distance in the depth buffer (another renderer, an "
											"upscaler or a post-process injector may draw into its own)", kMaxMisses));
					return a_req.then(std::nullopt);
				}
				g_mode = best;
				logger::info("camera: depth: the depth buffer reads ({}x{}, format {}, {} depth, planes {:.1f}..{:.0f}; {} of {} points on the actors "
							 "at their own distance); the framing checks use it",
					g_desc.width, g_desc.height, static_cast<int>(g_desc.format), Name(best), a_req.nearZ, a_req.farZ, bestN, a_req.anchors.size());
			} else if (a_req.Anchors(a_raw, g_mode) == 0) {
				// no actor at its own distance this time: trusted only when the values differ (a cleared buffer is flat)
				if (a_raw.empty() || std::ranges::all_of(a_raw, [&](float v) { return v == a_raw.front(); })) return a_req.then(std::nullopt);
			}
			std::vector<float> out;
			out.reserve(a_raw.size());
			for (const float d : a_raw) {
				const auto w = a_req.Linear(d, g_mode);
				out.push_back(w ? *w : std::numeric_limits<float>::infinity());
			}
			a_req.then(std::move(out));
		}

		void FailAll()
		{
			auto waiting = std::exchange(g_waiting, {});
			g_inFlight = false;
			if (g_freeWanted) FreeStaging();
			for (auto& r : waiting) r.then(std::nullopt);
		}

		void Poll()
		{
			if (!g_inFlight) return;
			const auto r = RE::BSGraphics::Renderer::GetSingleton();
			const auto ctx = r ? r->GetRuntimeData().context : nullptr;
			if (!ctx || !g_staging) return FailAll();
			W::D3D11_MAPPED_SUBRESOURCE m{};
			const W::HRESULT hr = ctx->Map(g_staging, 0, W::D3D11_MAP_READ, W::D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
			if (hr == kStillDrawing) {
				if (++g_polls < kMaxPolls) return Later(kPollMs, Poll);
				logger::info("camera: depth: the copy of the depth buffer wasn't ready in {} ms; this check uses the line tests", kPollMs * kMaxPolls);
				return FailAll();
			}
			if (hr < 0 || !m.data) {
				TurnOff(fmt::format("the copy of the depth buffer could not be read (0x{:08X})", static_cast<std::uint32_t>(hr)));
				return FailAll();
			}
			auto waiting = std::exchange(g_waiting, {});
			std::vector<std::vector<float>> raws;
			for (const auto& req : waiting) {
				std::vector<float> raw;
				raw.reserve(req.probes.size());
				for (const auto& p : req.probes) {
					const auto [x, y] = FrameCheck::PixelOf(p.x, p.y, g_desc.width, g_desc.height);
					raw.push_back(RawAt(m, x, y));
				}
				raws.push_back(std::move(raw));
			}
			ctx->Unmap(g_staging, 0);
			g_inFlight = false;
			if (g_freeWanted) FreeStaging();
			for (std::size_t i = 0; i < waiting.size(); ++i) Answer(waiting[i], raws[i]);
		}
	}

	void Read(std::vector<Probe> a_probes, std::vector<std::size_t> a_anchors, std::optional<FrameCheck::DepthFit> a_fit, Then a_then)
	{
		if (REL::Module::IsVR() || g_mode == Mode::Off || a_probes.empty()) return a_then(std::nullopt);
		const auto cam = RE::Main::WorldRootCamera();
		if (!cam) return a_then(std::nullopt);
		const auto& fr = cam->GetRuntimeData2().viewFrustum;
		if (fr.bOrtho || !(fr.fNear > 0.0f) || !(fr.fFar > fr.fNear)) return a_then(std::nullopt);
		// one copy at a time: a second check meanwhile (rare: the seat's and the page's) uses its lines only, never a copy
		// made before a camera cut it can't know about
		if (g_inFlight) return a_then(std::nullopt);
		g_waiting.push_back({ std::move(a_probes), std::move(a_anchors), std::move(a_then), fr.fNear, fr.fFar, a_fit });
		if (!Copy()) return FailAll();
		g_inFlight = true;
		g_polls = 0;
		Later(kPollMs, Poll);
	}

	bool Usable() { return !REL::Module::IsVR() && g_mode != Mode::Off; }

	void Release()
	{
		if (g_inFlight) g_freeWanted = true;
		else FreeStaging();
	}
}
