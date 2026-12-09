# Publish OStim VN to Nexus Mods

## Make a release

The archive is built on your own PC: the player file needs `data/OStimVN/scene-assets.json`, made from your installed
animation packs, and the DLL built with your CommonLib.

1. Bump `VERSION` and give `CHANGELOG.md` a `## <version>` section.
2. `python tools/check-scene-assets.py --generate data/OStimVN/scene-assets.json`, `tools\build.ps1`, then
   `tools\release.ps1 -Out <folder>`: `OStimVN-<version>.7z` and `SHA256SUMS.txt`.
3. Make the GitHub release `v<version>` with those two files as assets
   (`gh release create v<version> <folder>/OStimVN-<version>.7z <folder>/SHA256SUMS.txt`).

The Studio is released the same way from ostimvn-studio (its `tools\release.ps1` and its own nexus workflow, which
uploads into the Studio file group). The Jenassa example (`-Jenassa` there) is never a GitHub asset.

## Publish a GitHub release to Nexus

1. Open **Actions → nexus → Run workflow** on `main` and enter the published tag, such as `v0.13.0`.
2. Leave **dry_run** on. The workflow downloads the player archive, checks it against `SHA256SUMS.txt`, and reads
   the version's changelog from the tag. It checks the player file group, reports its latest version, and prints
   the calls it would make. The dry run only reads from Nexus.
3. To publish, run it again with the same tag and **dry_run** off.

The upload archives the previous Nexus file version, updates the mod version and adds the changelog section. A
rerun skips a version the file group already has, archived ones included. If the upload succeeded and adding the
changelog failed, add the entry in Nexus.

## Update the mod page text

The page description is `docs/release/nexus-description.bbcode` (settings that are not text: `nexus-page.md`).
`{{TAG}}` in it becomes the release tag. Edit the file in a PR, then:

1. Run **nexus** with **update_page** on and **dry_run** on (the default). Enter a tag to fill `{{TAG}}`, or leave it
   empty to use `VERSION`. The job reads the live mod, prints a diff (live against new) and uploads the live text as
   the `nexus-page-backup` artifact. Nothing is changed.
2. Read the diff. Nexus stores a description with `<br />` after each line break; the tool ignores that when it
   compares.
3. Run it again with **dry_run** off. It sends the description with `PATCH /mods/{id}` and reads the mod back to
   check that the stored text matches.

Only the description is sent. The summary stays as it is unless `docs/release/nexus-summary.txt` exists (at most 350
characters). A release never touches the page. A 4xx stops the run and prints Nexus's problem body. To restore the
old text, paste the backup artifact's `live-description.bbcode` over `nexus-description.bbcode` and run it again.

## Changelogs

The player upload posts the version's `CHANGELOG.md` section to `POST /mods/{id}/changelogs` (the v3 mod ID, not the
number in the page URL). Nexus makes one entry per line, so the workflow sends one plain line per change: no
`###` headings, wrapped lines joined, `Added:`, `Changed:` or `Fixed:` in front. The dry run prints those lines and
lists the changelogs Nexus already holds (`GET /mods/{id}/changelogs`). The endpoint only appends: a second post for
the same version adds more entries.

## One-time setup

Create one file group for each archive in Nexus Manage Files. Use Main for OStim VN, Miscellaneous for
OStim VN Studio, and Optional for Jenassa - Coin and Company (uploaded by hand). Use the stable file group IDs shown in the
Files tab's **Advanced** option or under **Manage Files**. The v3 API lists them in `data.mod_files[].id`.

Use a personal [Nexus API key](https://www.nexusmods.com/settings/api-keys) for an account that can manage the
mod. Set the secret and variables in this repository (and `NEXUS_API_KEY`, `NEXUS_GAME_DOMAIN`, `NEXUS_MOD_ID` and
`NEXUS_STUDIO_FILE_ID` in ostimvn-studio).

```sh
gh secret set NEXUS_API_KEY
gh variable set NEXUS_GAME_DOMAIN --body skyrimspecialedition
gh variable set NEXUS_MOD_ID --body 201738
gh variable set NEXUS_PLAYER_FILE_ID --body "<OStim VN file group ID>"
```

Without a key, a dry run prints a provisional plan with group membership and versions unverified.
