#pragma once

namespace OSV
{
	// Characters: the game's NPCs (every loaded plugin, modded ones included), the actors near the player, and their
	// portraits. A character's id is "<plugin>|<local form id, 6 hex>" of its base NPC (it survives load-order changes);
	// the main character is "player".
	// Portraits come in packs: Data/OStimVN/portraits/<pack>/pack.json + <plugin>/<form id>/<emotion>.png (or player/).
	// MO2 mods ship packs as their own folders; the player's uploads go to editable packs ("user" = "My portraits").
	// Settings: Data/SKSE/Plugins/OStimVN/portraits.json { characters: { id: { hidden, facing, scale, pack } },
	// packOrder, disabled }. Thread-safe: game data is read on the game thread.
	namespace Characters
	{
		std::string IdOf(RE::Actor* a_actor);                  // game thread
		json        Search(const std::string& a_query, std::size_t a_limit);
		json        Nearby(float a_radius);
		json        Packs();                                   // [{ id, name, author, version, description, facing, scale, editable, characters }]
		json        Portraits(const std::string& a_id);       // [{ pack, name, editable, facing, scale, images: { emotion: url } }]
		json        PortraitSettings(bool a_includeStory);
		bool        SetPortraitSettings(const std::string& a_id, const json& a_settings, std::string& a_err);
		bool        SetPackSettings(const json& a_settings, std::string& a_err);   // { packOrder, disabled }
		std::string CreatePack(const std::string& a_name, std::string& a_err);    // an editable pack; returns its id
		bool        SavePortrait(const std::string& a_pack, const std::string& a_id, const std::string& a_emotion, const std::string& a_png, std::string& a_err);
		bool        DeletePortrait(const std::string& a_pack, const std::string& a_id, const std::string& a_emotion, std::string& a_err);
		std::filesystem::path PortraitRoot();
	}
}
