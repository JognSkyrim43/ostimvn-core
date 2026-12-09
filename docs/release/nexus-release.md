# Publish OStim VN to Nexus Mods

## Publish an existing GitHub release

1. Open **Actions → nexus → Run workflow** on `main` and enter a published tag such as `v0.10.1`.
2. Leave **dry_run** enabled. The workflow downloads the selected archives, checks them against
   `SHA256SUMS.txt`, and reads the version's changelog from the tag. With the API key configured, it verifies
   all three Nexus file groups, reports their latest active versions, and prints the calls for any selected
   version that is missing. The dry run only reads from Nexus.
3. To publish, run **nexus** again with the same tag and **dry_run** disabled. Use **player**, **studio**, and
   **jenassa** to choose the archives. The workflow only reads from GitHub.

The manual **release** workflow builds a new version and creates its GitHub draft. Enable **nexus** to run
the same Nexus steps after the draft is ready. **nexus_dry_run** defaults to enabled. Use **nexus** for tags
that already have a published GitHub release.

Each upload archives the previous Nexus file version. The player upload also updates the mod version and
adds the full changelog section. Reruns skip versions already in the file group, including archived
versions. If the player upload succeeded and adding the changelog failed, add the entry in Nexus.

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
OStim VN Studio, and Optional for Jenassa - Coin and Company. Use the stable file group IDs shown in the
Files tab's **Advanced** option or under **Manage Files**. The v3 API lists them in `data.mod_files[].id`.

Use a personal [Nexus API key](https://www.nexusmods.com/settings/api-keys) for an account that can manage the
mod. From this repository, set the secret and variables.

```sh
gh secret set NEXUS_API_KEY
gh variable set NEXUS_GAME_DOMAIN --body skyrimspecialedition
gh variable set NEXUS_MOD_ID --body 201738
gh variable set NEXUS_PLAYER_FILE_ID --body "<OStim VN file group ID>"
gh variable set NEXUS_STUDIO_FILE_ID --body "<OStim VN Studio file group ID>"
gh variable set NEXUS_JENASSA_FILE_ID --body "<Jenassa file group ID>"
```

Without a key, a dry run prints a provisional plan with group membership and versions unverified.
