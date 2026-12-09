# Nexus page settings: OStim VN

The page text (BBCode) lives in `nexus-description.bbcode`, the single source. The **nexus** workflow publishes it
(`update_page`, see `nexus-release.md`). Preview it with `node tools/nexus-preview.js`. This file keeps only the
settings that are not part of the text.

Style: short and plain, in the author's voice. Say the problem, what the mod does, then lists. No intros that set a
mood, no "framework" pitch, no paragraph that repeats a list.

Page settings (not part of the text):

- Name: `OStim VN - Visual Novel Dialogue for OStim`
- Summary (max 350 chars): `Adds VN elements and dialogue to your OStim scenes. You scroll through the dialogue and get to new scenes, no keypad or hotkey layer needed. Choices change the story, portraits show emotion, and stories can be in several languages. Write your own stories in OStim VN Studio.`
- Category: User Interface. Adult content: **on**. Content tags: Sexualised. AI tags: AI-Generated Content, AI Media. Generative AI usage: AI Assisted; "Describe how AI assisted you": `The code was written with an AI coding agent (Claude), directed and tested by me. The example stories' dialogue was drafted with it too, and the example character portraits were made with an image model. I chose the features, reviewed the code and playtested everything in game.`
- Requirements tab: SKSE64 (off-site), Address Library for SKSE Plugins, OStim Standalone (7.4a+),
  Magelight UI (1.9.2+), Cinematic OStim Camera (note: "strongly recommended"), SkyUI, MCM Helper.
- Files: MAIN `OStim VN` (`OStimVN-<x.y.z>.7z`, includes the MCM);
  OPTIONAL `Jenassa: Coin and Company` (`OStimVN-Jenassa-<x.y.z>.7z`, the example story mod);
  MISCELLANEOUS `OStim VN Studio` (`OStimVN-Studio-<x.y.z>.7z`, the desktop app).
- Images: the overlay in a scene, a choice, the portraits changing emotion, the Studio. Video: the Jenassa story.
