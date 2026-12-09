# Changelog

## 0.13.0

- Split into two repos: the mod is here, the Studio moved to
  [ostimvn-studio](https://github.com/JognSkyrim43/ostimvn-studio). Versions 0.9.0 to 0.12.0 came from the earlier
  combined repo.
- Studio fixes: the app no longer skips packs made for API 3 (all watch stories), and would_play gives a story's
  versions the same fields from the main story as the game does, watch stories included.
- The example and test stories in the repos are SFW stand-ins now. The mod plays any story the same as before.
- SkyrimNet (optional): when a story ends, each character in it remembers a short summary of what happened. It comes up
  in later conversations, not on the spot. Stories can write their own summary (`memory`, also per end beat, and
  `memoryInterrupted` for a story cut short); others get a generic line. MCM > Story options > SkyrimNet turns it or
  the generic line off. Without SkyrimNet nothing changes.
- The test fixture for quest starts on Activate is now a greeting on human NPCs (`spec/fixtures/OSVEx_GreetActivate.esp`).
