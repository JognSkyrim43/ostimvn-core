# Changelog

## 0.13.0 (unreleased)

- OStim VN now has its own repo. The Studio moved to
  [ostimvn-studio](https://github.com/JognSkyrim43/ostimvn-studio). Versions 0.9.0 to 0.12.0 came from the earlier
  combined repo.
- SkyrimNet (optional): when a story ends, each character in it remembers a short summary of what happened. It comes up
  in later conversations, not on the spot. Stories can write their own summary (`memory`, also per end beat, and
  `memoryInterrupted` for a story cut short); others get a generic line. MCM > Story options > SkyrimNet turns it or
  the generic line off. Without SkyrimNet nothing changes.
- The test fixture for quest starts on Activate is now a greeting on human NPCs (`spec/fixtures/OSVEx_GreetActivate.esp`).
