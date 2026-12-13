# Stage OStim VN into a mod folder layout:
#   <Out>\SKSE\Plugins\OStimVN.dll (+ .pdb in dev mode) and OStimVN.ini
#   <Out>\Magelight\OStimVN\views\OStimVN\  (the pages: index.html, characters.html, css, js, data)
#   <Out>\OStimVN\scene-assets.json         (the scene asset index the DLL reads, from data\OStimVN\ when generated)
#   <Out>\OStimVN\portraits\<pack>\         (the built-in portrait packs from packs\)
#   <Out>\OStimVN\scripts\ostimvn\          (dev installs only: the dev test pack from tests\packs\ostimvn)
#   <Out>\Scripts\OStimVN.pex, Source\Scripts\OStimVN.psc   (the Papyrus API)
#   <Out>\OStimVN.esp, <Out>\MCM\Config\OStimVN\, <Out>\Scripts\OStimVN_MCM.pex, <Out>\Source\Scripts\OStimVN_MCM.psc
#                                           (the MCM, from data\: MCM Helper's config, the ESL plugin with its quest, its script)
# -Release (tools\release.ps1 uses it) builds the player file instead of a dev install:
#   no .pdb, no dev test material (overlay\js\test.js, the dev test pack), the committed .pex files only,
#   scrubbed with tools\pex-scrub.js, and OStimVN\docs\ (README.txt, LICENSE.txt, THIRD-PARTY-NOTICES.txt).
#   A dev install (no -Release) sets [Dev] Commands = 1 in the staged OStimVN.ini (the OSVTest command); a release keeps 0.
# usage: tools\stage.ps1 [-BuildDir <cmake build folder>] [-Out <folder>] [-Release]
#   -BuildDir defaults to the machine config's buildOut (env OSV_OUT or local.config.json, see tools\config.ps1)
param(
	[string]$BuildDir = "",
	[string]$Out = (Join-Path $PSScriptRoot "..\stage"),
	[switch]$Release
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "config.ps1"); $cfg = Get-OsvConfig
. (Join-Path $PSScriptRoot "lib\stage-stamp.ps1")
if (-not $BuildDir) { $BuildDir = $cfg.buildOut }
$root = $cfg.root
$version = (Get-Content -Raw $cfg.versionFile).Trim()
$dll = Join-Path $BuildDir "OStimVN.dll"
if (-not (Test-Path $dll)) { throw "not built: $dll (run dll\build.cmd)" }

if (Test-Path $Out) { Remove-Item -Recurse -Force $Out }
$plugins = Join-Path $Out "SKSE\Plugins"
$view = Join-Path $Out "Magelight\OStimVN\views\OStimVN"
New-Item -ItemType Directory -Force $plugins, $view | Out-Null

Copy-Item $dll $plugins
$pdb = Join-Path $BuildDir "OStimVN.pdb"
if (-not $Release -and (Test-Path $pdb)) { Copy-Item $pdb $plugins }
Copy-Item (Join-Path $root "data\OStimVN.ini") $plugins
$ini = Join-Path $plugins "OStimVN.ini"
$iniText = [IO.File]::ReadAllText($ini)
if ($iniText -notmatch '(?m)^Commands = 0\r?$') { throw "data\OStimVN.ini: no 'Commands = 0' line ([Dev])" }
# dev installs get the dev console command OSVTest ([Dev] Commands = 1); the player file keeps it off
if (-not $Release) { [IO.File]::WriteAllText($ini, ($iniText -replace '(?m)^Commands = 0(\r?)$', 'Commands = 1$1'), (New-Object Text.UTF8Encoding $false)) }
Copy-Item -Recurse (Join-Path $root "overlay\*") $view   # the overlay page (its dev harness is overlay-dev\, not staged)
# the scene asset index (data\OStimVN\scene-assets.json, git-ignored, made on your PC from your installed animation
# packs): OStimVN.dll reads it as Data\OStimVN\scene-assets.json (Scene.cpp) and treats a missing file as empty
New-Item -ItemType Directory -Force (Join-Path $Out "OStimVN") | Out-Null
$sceneAssets = Join-Path $root "data\OStimVN\scene-assets.json"
if (Test-Path $sceneAssets) { Copy-Item $sceneAssets (Join-Path $Out "OStimVN\scene-assets.json") }
else { Write-Warning "no data\OStimVN\scene-assets.json: staged without it (missing-prop warnings off). Make it with: python tools\check-scene-assets.py --generate data\OStimVN\scene-assets.json" }
if ($Release) {
	# OSVTest's page side (view/js/test.js): app.js loads it only for a dev test thread, and runs without it
	Remove-Item -Force (Join-Path $view "js\test.js")
}
# the built-in portrait packs: <Out>\OStimVN\portraits\<pack>\ (Data/OStimVN/portraits, docs/packs.md). Dev installs only:
# the player file ships no portraits for now (without a pack the stage simply shows none)
if (-not $Release) {
	$packs = Join-Path $Out "OStimVN\portraits"
	New-Item -ItemType Directory -Force $packs | Out-Null
	Copy-Item -Recurse (Join-Path $root "packs\*") $packs
}
# the dev test pack tests\packs\ostimvn (osvdev-basic, trigger "test", played by OSVTest): dev installs only, as
# <Out>\OStimVN\scripts\ostimvn\ (Data/OStimVN/scripts, docs/api.md). The player file ships no script pack.
if (-not $Release) {
	$scripts = Join-Path $Out "OStimVN\scripts"
	New-Item -ItemType Directory -Force $scripts | Out-Null
	Copy-Item -Recurse (Join-Path $root "tests\packs\ostimvn") $scripts
}

# Papyrus: both sources under Source\Scripts (the SE convention), the compiled scripts under Scripts.
# The repo commits the compiled .pex files (CI can't compile Papyrus): dll\papyrus\OStimVN.pex and
# data\Scripts\OStimVN_MCM.pex, scrubbed with tools\pex-scrub.js. A fresh local compile of the API
# (houseCARL compile_script against dll\papyrus\stubs, to out\papyrus\Scripts) wins in dev mode when it is newer.
$srcDir = Join-Path $Out "Source\Scripts"
$pexDir = Join-Path $Out "Scripts"
New-Item -ItemType Directory -Force $srcDir, $pexDir | Out-Null
function Use-Pex([string]$name, [string]$psc, [string[]]$candidates) {
	Copy-Item $psc $srcDir
	$found = $candidates | Where-Object { Test-Path $_ } | Sort-Object { (Get-Item $_).LastWriteTime } -Descending | Select-Object -First 1
	if (-not $found) { Write-Warning "no $name.pex: it is not staged (compile $psc)"; return }
	if ((Get-Item $found).LastWriteTime -lt (Get-Item $psc).LastWriteTime) { Write-Warning "$found is older than $psc : recompile it" }
	Copy-Item $found (Join-Path $pexDir "$name.pex")
}
$apiPex = @(Join-Path $root "dll\papyrus\OStimVN.pex")
if (-not $Release) { $apiPex += Join-Path $root "out\papyrus\Scripts\OStimVN.pex" }
Use-Pex "OStimVN" (Join-Path $root "dll\papyrus\OStimVN.psc") $apiPex
Use-Pex "OStimVN_Destination" (Join-Path $root "dll\papyrus\OStimVN_Destination.psc") @(Join-Path $root "dll\papyrus\OStimVN_Destination.pex")
if (-not (Test-Path (Join-Path $pexDir "OStimVN_Destination.pex"))) { throw "Missing destination API" }

# the MCM (data\): OStimVN.esp (ESL, quest OSV_MCMQuest, made with houseCARL), MCM Helper's config, the MCM script.
# Compile data\Source\Scripts\OStimVN_MCM.psc with houseCARL compile_script (import_dirs = dll\papyrus;dll\papyrus\stubs,
# auto_imports=false, out_path = data) to data\Scripts\OStimVN_MCM.pex, then scrub it (node tools\pex-scrub.js).
$data = Join-Path $root "data"
Copy-Item (Join-Path $data "OStimVN.esp") $Out
Copy-Item -Recurse (Join-Path $data "MCM") (Join-Path $Out "MCM")
Copy-Item -Recurse (Join-Path $data "Interface") (Join-Path $Out "Interface")
$translations = Join-Path $Out "Interface\Translations"
# SKSE only loads the current language's file. Use the merged English labels for the other game languages.
foreach ($language in @("CZECH", "FRENCH", "GERMAN", "ITALIAN", "JAPANESE", "POLISH", "SPANISH")) {
	Copy-Item (Join-Path $translations "OStimVN_ENGLISH.txt") (Join-Path $translations "OStimVN_$language.txt")
}
Use-Pex "OStimVN_MCM" (Join-Path $data "Source\Scripts\OStimVN_MCM.psc") @(Join-Path $data "Scripts\OStimVN_MCM.pex")

if ($Release) {
	# no compiling user or machine name in the shipped scripts
	node (Join-Path $root "tools\pex-scrub.js") (Get-ChildItem $pexDir -Filter *.pex | ForEach-Object FullName)
	if ($LASTEXITCODE) { throw "pex-scrub failed" }
	$docs = Join-Path $Out "OStimVN\docs"
	New-Item -ItemType Directory -Force $docs | Out-Null
	Copy-Item $cfg.licenseFile (Join-Path $docs "LICENSE.txt")
	Copy-Item $cfg.exceptionsFile (Join-Path $docs "LICENSE-EXCEPTIONS.md")
	Copy-Item (Join-Path $root "THIRD-PARTY-NOTICES.md") (Join-Path $docs "THIRD-PARTY-NOTICES.txt")
	$readme = (Get-Content -Raw (Join-Path $root "data\README.txt")).Replace("{version}", $version)
	[IO.File]::WriteAllText((Join-Path $docs "README.txt"), $readme.Replace("`r`n", "`n").Replace("`n", "`r`n"), (New-Object Text.UTF8Encoding $false))
}

$ErrorActionPreference = "Continue"   # git writes to stderr with no commit yet; that must not stop staging
$sha = (cmd /c "git -C `"$root`" rev-parse --short HEAD 2>nul")
if (-not $sha) { $sha = "nocommit" }
$dirty = if (cmd /c "git -C `"$root`" status --porcelain 2>nul") { "+dirty" } else { "" }
$build = [ordered]@{ version = $version; git = "$sha$dirty" }
if (-not $Release) { $build.staged = (Get-Date -Format "yyyy-MM-dd HH:mm") }   # a release stays byte-identical per commit
$build | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $view "build.json")
# tools\install.ps1 refuses a stage whose inputs have changed since (overlay, data, packs, papyrus, the DLL)
[IO.File]::WriteAllText((Join-Path $Out ".stage-stamp"), ((Get-OsvStageStamp $root $dll) + $(if ($Release) { " release" } else { "" })))
Write-Host "STAGED $Out (version $version, git $sha$dirty$(if ($Release) { ', release' }))"
