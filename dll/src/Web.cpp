// The local web server (cpp-httplib, MIT): 127.0.0.1:<WebPort> only, never the network.
//   /                       the page files (Data/Magelight/OStimVN/views/OStimVN): characters.html, index.html, ...
//   /portraits/...          the portrait images (Data/OStimVN/portraits)
//   GET  /api/info          { version, port }
//   GET  /api/settings      the overlay's own settings (Settings.cpp PageSettings: the page's Settings panel = the MCM)
//   POST /api/settings      body: some of them; saved like the page's op "settings", and the overlay takes them (202)
//   GET  /api/scenes                   OStim's scenes (the scene files): [{ id, name, pack, actors, navigations, destination,
//                                      furniture, length, speeds }]; actors: [{ intendedSex, type, dominant }] (Scenes.cpp)
//   GET  /api/actor-types              OStim's actor types from its actor-properties files, plus "npc": ["npc", "troll", ...]
//   GET  /api/characters?q=&limit=     NPCs from every loaded plugin (no q: the unique, named ones; a
//                                      race without ActorTypeNPC adds "creature": true)
//   GET  /api/nearby?radius=           the main character and the actors near them
//   GET  /api/packs                    the portrait packs: [{ id, name, author, version, description, editable, characters }]
//   POST /api/packs                    body: { name } -> a new editable pack { id }
//   GET  /api/portraits?id=            the character's images in every pack, with priority, optional role, sex and linked story name
//   GET  /api/portrait-settings        { characters: { id: { hidden, facing, scale, pack } }, packOrder, disabled }; ?playing=1 adds playingStory
//   POST /api/portrait-settings?id=    body: { hidden, facing, scale, pack } (an empty object forgets the character)
//   POST /api/pack-settings            body: { packOrder, disabled }
//   PUT  /api/portrait?pack=&id=&emotion=   body: the PNG / WebP image (editable packs; no pack: "user")
//   DELETE /api/portrait?pack=&id=&emotion=
//   POST /api/apply                    the Characters page's Save: the overlay reloads the portraits now
//   GET  /portraits-dim/...            a portrait darkened (the overlay shows it over a figure that is not speaking:
//                                      Magelight draws no CSS filter and no images on a canvas), PNG, cached
// The in-game page is a file:// page, so every answer allows any origin (CORS); the server only binds 127.0.0.1.
// httplib pulls in <windows.h>; this file only routes, the game data lives in Characters.cpp.
#include "Common.h"
#include "Settings.h"
#include "View.h"
#include "Scripts.h"
#include "Characters.h"
#include "Scenes.h"
#include "Web.h"

#include <httplib.h>   // needs the Windows 10 API level: _WIN32_WINNT is set for the whole target (CMakeLists.txt)
#include <shellapi.h>  // ShellExecute: the Characters page in the default browser
#pragma comment(lib, "shell32.lib")
#include <wincodec.h>   // WIC: the darkened portrait copies (/portraits-dim)
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace OSV::Web
{
	namespace
	{
		std::unique_ptr<httplib::Server> g_server;
		std::atomic<std::uint32_t>      g_port{ 0 };

		void Json(httplib::Response& a_res, const json& a_j, int a_status = 200)
		{
			a_res.status = a_status;
			a_res.set_content(a_j.dump(), "application/json; charset=utf-8");
		}
		void Fail(httplib::Response& a_res, const std::string& a_err, int a_status = 400) { Json(a_res, { { "error", a_err } }, a_status); }

		/** the image at a_path with its colour darkened to a_keep (0..1) and its transparency kept, as PNG; empty on failure */
		std::string Darken(const std::filesystem::path& a_path, float a_keep)
		{
			static thread_local bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
			(void)com;
			IWICImagingFactory* f = nullptr;
			if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return {};
			std::string out;
			IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* conv = nullptr;
			IStream* st = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* fe = nullptr;
			UINT w = 0, h = 0;
			if (SUCCEEDED(f->CreateDecoderFromFilename(a_path.wstring().c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
				SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
				SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) &&
				SUCCEEDED(conv->GetSize(&w, &h)) && w && h && w <= 8192 && h <= 8192) {
				std::vector<BYTE> px(static_cast<std::size_t>(w) * h * 4);
				if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(px.size()), px.data()))) {
					for (std::size_t i = 0; i < px.size(); i += 4)
						for (int c = 0; c < 3; ++c) px[i + c] = static_cast<BYTE>(px[i + c] * a_keep);
					WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
					if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &st)) && SUCCEEDED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
						SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&fe, nullptr)) &&
						SUCCEEDED(fe->Initialize(nullptr)) && SUCCEEDED(fe->SetSize(w, h)) && SUCCEEDED(fe->SetPixelFormat(&fmt)) &&
						IsEqualGUID(fmt, GUID_WICPixelFormat32bppBGRA) &&
						SUCCEEDED(fe->WritePixels(h, w * 4, static_cast<UINT>(px.size()), px.data())) && SUCCEEDED(fe->Commit()) && SUCCEEDED(enc->Commit())) {
						HGLOBAL hg = nullptr;
						if (SUCCEEDED(GetHGlobalFromStream(st, &hg))) {
							STATSTG ss{};
							st->Stat(&ss, STATFLAG_NONAME);
							if (const auto p = static_cast<const char*>(GlobalLock(hg))) {
								out.assign(p, static_cast<std::size_t>(ss.cbSize.QuadPart));
								GlobalUnlock(hg);
							}
						}
					}
				}
			}
			for (IUnknown* u : std::initializer_list<IUnknown*>{ fe, enc, st, conv, frame, dec, f })
				if (u) u->Release();
			return out;
		}

		std::mutex                                  g_dimLock;
		std::unordered_map<std::string, std::string> g_dim;   // url path -> darkened PNG
	}

	std::string Base() { return g_port.load() ? "http://127.0.0.1:" + std::to_string(g_port.load()) : std::string(); }

	bool OpenInBrowser(const std::string& a_path)
	{
		if (!g_port.load()) return false;
		const auto url = Base() + a_path;
		const auto r = reinterpret_cast<std::intptr_t>(ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
		logger::info("web: opened {} in the default browser ({})", url, r > 32 ? "ok" : "failed " + std::to_string(r));
		return r > 32;
	}

	void Start()
	{
		const auto port = GetSettings().webPort;
		if (!port) {
			logger::info("web: WebPort = 0, the web server is off");
			return;
		}
		g_server = std::make_unique<httplib::Server>();
		auto& s = *g_server;
		s.set_payload_max_length(16 * 1024 * 1024);
		s.set_default_headers({ { "Access-Control-Allow-Origin", "*" }, { "Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS" },
			{ "Access-Control-Allow-Headers", "Content-Type" }, { "Cache-Control", "no-store" } });
		s.Options(R"(.*)", [](const httplib::Request&, httplib::Response& res) { res.status = 204; });

		const auto view = std::filesystem::path(GameRelative("Data/Magelight/OStimVN/views/OStimVN"));
		const auto portraits = Characters::PortraitRoot();
		std::error_code ec;
		std::filesystem::create_directories(portraits, ec);
		if (!s.set_mount_point("/portraits", portraits.string())) logger::warn("web: cannot serve {}", portraits.string());
		if (!s.set_mount_point("/", view.string())) logger::warn("web: cannot serve {}", view.string());

		s.Get(R"(/portraits-dim/(.+))", [portraits](const httplib::Request& req, httplib::Response& res) {
			const auto rel = std::filesystem::path(req.matches[1].str()).lexically_normal();
			if (rel.empty() || rel.is_absolute() || rel.generic_string().starts_with("..")) return Fail(res, "bad path", 404);
			std::string png;
			{
				std::scoped_lock l(g_dimLock);
				if (const auto it = g_dim.find(rel.generic_string()); it != g_dim.end()) png = it->second;
			}
			if (png.empty()) {
				png = Darken(portraits / rel, 0.5f);
				if (png.empty()) return Fail(res, "cannot darken " + rel.generic_string(), 404);
				std::scoped_lock l(g_dimLock);
				g_dim[rel.generic_string()] = png;
			}
			res.set_content(png, "image/png");
		});
		s.Get("/api/info", [port](const httplib::Request&, httplib::Response& res) { Json(res, { { "version", OSV_VERSION_STRING }, { "api", kApiVersion }, { "port", port } }); });
		s.Get("/api/settings", [](const httplib::Request&, httplib::Response& res) { Json(res, PageSettings()); });
		s.Post("/api/settings", [](const httplib::Request& req, httplib::Response& res) {
			json patch;
			try {
				patch = json::parse(req.body);
			} catch (...) {
				return Fail(res, "the body is not JSON");
			}
			if (!patch.is_object()) return Fail(res, "an object is needed");
			SKSE::GetTaskInterface()->AddTask([patch]() {
				std::string err;
				if (!SetPageSettings(patch, err)) logger::warn("web: settings: {}", err);
				if (View::Ready()) View::Send(json{ { "type", "settings" }, { "data", PageSettings() } }.dump());
			});
			Json(res, { { "ok", true } }, 202);
		});
		s.Get("/api/characters", [](const httplib::Request& req, httplib::Response& res) {
			const auto limit = req.has_param("limit") ? std::clamp(std::stoi(req.get_param_value("limit")), 1, 2000) : 300;
			Json(res, Characters::Search(req.get_param_value("q"), static_cast<std::size_t>(limit)));
		});
		s.Get("/api/nearby", [](const httplib::Request& req, httplib::Response& res) {
			const auto r = req.has_param("radius") ? std::clamp(std::stof(req.get_param_value("radius")), 100.0f, 20000.0f) : 3000.0f;
			Json(res, Characters::Nearby(r));
		});
		s.Get("/api/portraits", [](const httplib::Request& req, httplib::Response& res) { Json(res, Characters::Portraits(req.get_param_value("id"))); });
		s.Get("/api/packs", [](const httplib::Request&, httplib::Response& res) { Json(res, Characters::Packs()); });
		s.Get("/api/scenes", [](const httplib::Request&, httplib::Response& res) {   // OStim's scene files, read once (Scenes.cpp)
			res.set_content(Scenes::All().dump(-1, ' ', false, json::error_handler_t::replace), "application/json; charset=utf-8");
		});
		s.Get("/api/actor-types", [](const httplib::Request&, httplib::Response& res) { Json(res, Scenes::ActorTypes()); });   // read once (Scenes.cpp)
		s.Get("/api/scripts", [](const httplib::Request&, httplib::Response& res) { Json(res, Scripts::All()); });   // loaded at kDataLoaded; thread-safe
		s.Post("/api/packs", [](const httplib::Request& req, httplib::Response& res) {
			std::string err;
			try {
				const auto body = req.body.empty() ? json::object() : json::parse(req.body);
				const auto id = Characters::CreatePack(body.value("name", std::string("My portraits")).substr(0, 80), err);
				if (id.empty()) return Fail(res, err);
				Json(res, { { "id", id } });
			} catch (const std::exception& e) { Fail(res, std::string("bad JSON: ") + e.what()); }
		});
		s.Post("/api/pack-settings", [](const httplib::Request& req, httplib::Response& res) {
			std::string err;
			try {
				if (!Characters::SetPackSettings(json::parse(req.body), err)) return Fail(res, err);
				Json(res, { { "ok", true } });
			} catch (const std::exception& e) { Fail(res, std::string("bad JSON: ") + e.what()); }
		});
		s.Get("/api/portrait-settings", [](const httplib::Request& req, httplib::Response& res) {
			Json(res, Characters::PortraitSettings(req.get_param_value("playing") == "1"));
		});
		s.Post("/api/portrait-settings", [](const httplib::Request& req, httplib::Response& res) {
			std::string err;
			try {
				const auto body = req.body.empty() ? json::object() : json::parse(req.body);
				if (!Characters::SetPortraitSettings(req.get_param_value("id"), body, err)) return Fail(res, err);
				Json(res, { { "ok", true } });
			} catch (const std::exception& e) { Fail(res, std::string("bad JSON: ") + e.what()); }
		});
		s.Put("/api/portrait", [](const httplib::Request& req, httplib::Response& res) {
			std::string err;
			if (!Characters::SavePortrait(req.get_param_value("pack"), req.get_param_value("id"), req.get_param_value("emotion"), req.body, err)) return Fail(res, err);
			Json(res, { { "ok", true } });
		});
		s.Delete("/api/portrait", [](const httplib::Request& req, httplib::Response& res) {
			std::string err;
			if (!Characters::DeletePortrait(req.get_param_value("pack"), req.get_param_value("id"), req.get_param_value("emotion"), err)) return Fail(res, err, 404);
			Json(res, { { "ok", true } });
		});
		s.Post("/api/apply", [](const httplib::Request&, httplib::Response& res) {
			logger::info("web: apply (the Characters page saved): the overlay reloads portraits");
			{
				std::scoped_lock l(g_dimLock);
				g_dim.clear();   // images may have changed
			}
			SKSE::GetTaskInterface()->AddTask([]() { View::Send(R"({"type":"portraits","data":{}})"); });
			Json(res, { { "ok", true } });
		});
		s.set_exception_handler([](const httplib::Request& req, httplib::Response& res, std::exception_ptr ep) {
			std::string what = "error";
			try { std::rethrow_exception(ep); } catch (const std::exception& e) { what = e.what(); } catch (...) {}
			logger::warn("web: {} {} failed: {}", req.method, req.path, what);
			Fail(res, what, 500);
		});

		if (!s.bind_to_port("127.0.0.1", static_cast<int>(port))) {
			logger::error("web: port {} is taken; the Characters page is off (set WebPort in OStimVN.ini)", port);
			g_server.reset();
			return;
		}
		g_port = port;
		std::thread([]() { g_server->listen_after_bind(); }).detach();
		logger::info("web: http://127.0.0.1:{}/characters.html (serving {})", port, view.string());
	}
}
