# Copy the staged mod into the MO2 instance as its own mod folder (default <mo2>\mods\<installMod>, from the machine
# config: env vars or local.config.json, see tools\config.ps1). The folder is ours: its SKSE, Magelight, OStimVN, Scripts, MCM, Source and Interface folders and OStimVN.esp
# are replaced. Enabling it in the profile is a separate step
# (modlist.txt, MO2 closed, backup first; see the workspace CLAUDE.md).
# Refuses a stale stage (overlay, data, packs, Papyrus or the DLL changed since tools\stage.ps1 ran), because it would
# install old files and still say INSTALLED. -Force skips that check.
# Also refuses with less than 3 GB free on the mod folder's drive. No mod files are backed up (rollback = stage and
# install an older commit). With "backups" set, an install into the instance first snapshots its modlist.txt,
# plugins.txt, loadorder.txt and ModOrganizer.ini there; with "changelog" set, it logs the installed commit.
# usage: tools\install.ps1 [-Stage <folder>] [-ModDir <folder>] [-Force]
param(
	[string]$Stage = (Join-Path $PSScriptRoot "..\stage"),
	[string]$ModDir = "",
	[switch]$Force
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "config.ps1"); $cfg = Get-OsvConfig
if (-not $ModDir) {
	if (-not $cfg.mods) { throw "no MO2 instance configured: set `"mo2`" in local.config.json (or OSV_MO2), or pass -ModDir" }
	$ModDir = Join-Path $cfg.mods $cfg.installMod
}
if (-not (Test-Path (Join-Path $Stage "SKSE\Plugins\OStimVN.dll"))) { throw "nothing staged in $Stage (run tools\stage.ps1)" }
if (-not $Force) {
	. (Join-Path $PSScriptRoot "lib\stage-stamp.ps1")
	$stampFile = Join-Path $Stage ".stage-stamp"
	$staged = if (Test-Path $stampFile) { [IO.File]::ReadAllText($stampFile).Trim() } else { "" }
	$now = Get-OsvStageStamp $cfg.root (Join-Path $cfg.buildOut "OStimVN.dll")
	if ($staged -ne $now -and $staged -ne "$now release") {
		throw "the stage is stale (overlay, data, packs, Papyrus or the DLL changed since it was staged, or it has no stamp): run tools\stage.ps1 first, or pass -Force"
	}
}
if (Get-Process SkyrimSE -ErrorAction SilentlyContinue) { throw "Skyrim is running: OStimVN.dll is in use" }
$ModDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ModDir)
$drive = [IO.Path]::GetPathRoot($ModDir)
$free = ([IO.DriveInfo]$drive).AvailableFreeSpace
if ($free -lt 3GB) {
	throw ("Install refused: only {0:N1} GB free on {1} (at least 3 GB is needed). Free some space and run again; nothing was installed." -f ($free / 1GB), $drive)
}

# only an install into the configured instance changes it: snapshot the profile lists and ModOrganizer.ini first
$inInstance = $cfg.mo2 -and $cfg.mods -and $ModDir.StartsWith([IO.Path]::GetFullPath($cfg.mods).TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)
$snapshot = ""
if ($inInstance -and $cfg.backups) {
	$snapshot = Join-Path $cfg.backups ("{0}-core-install" -f (Get-Date -Format 'yyyyMMdd-HHmmss'))
	New-Item -ItemType Directory -Force $snapshot | Out-Null
	$profiles = Join-Path $cfg.mo2 "profiles"
	if (Test-Path -LiteralPath $profiles) {
		foreach ($p in Get-ChildItem -LiteralPath $profiles -Directory) {
			foreach ($name in "modlist.txt", "plugins.txt", "loadorder.txt") {
				$file = Join-Path $p.FullName $name
				if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { continue }
				$to = Join-Path $snapshot "profiles\$($p.Name)"
				New-Item -ItemType Directory -Force $to | Out-Null
				Copy-Item -LiteralPath $file -Destination $to
			}
		}
	}
	$ini = Join-Path $cfg.mo2 "ModOrganizer.ini"
	if (Test-Path -LiteralPath $ini) { Copy-Item -LiteralPath $ini -Destination $snapshot }
}

New-Item -ItemType Directory -Force $ModDir | Out-Null
foreach ($sub in "SKSE", "Magelight", "OStimVN", "Scripts", "MCM", "Source", "Interface") {
	$dst = Join-Path $ModDir $sub
	if (Test-Path $dst) { Remove-Item -Recurse -Force $dst }
	if (Test-Path (Join-Path $Stage $sub)) { Copy-Item -Recurse (Join-Path $Stage $sub) $dst }
}
# the MCM's plugin (ESL); enabling it in plugins.txt / loadorder.txt is a separate step (MO2 closed, backup first)
Copy-Item -Force (Join-Path $Stage "OStimVN.esp") $ModDir
$meta = Join-Path $ModDir "meta.ini"
if (-not (Test-Path $meta)) {
	$ver = (Get-Content -Raw $cfg.versionFile).Trim()
	"[General]`r`ngameName=SkyrimSE`r`nmodid=0`r`nversion=$ver`r`ninstalled=true`r`ncomments=OStim VN dev build: dialogue and scene panel over OStim scenes (installed by tools\install.ps1).`r`n" | Set-Content -Encoding utf8 $meta
}
Write-Host "INSTALLED $ModDir"
if ($inInstance -and $cfg.changelog) {
	$commit = & git -C $cfg.root rev-parse --short HEAD
	if (-not $commit) { $commit = "unknown" }
	elseif (& git -C $cfg.root status --porcelain --untracked-files=no) { $commit = "$commit+uncommitted" }
	$entry = "`n- {0} - OStim VN core installed (tools\install.ps1), commit {1}, into {2}." -f (Get-Date -Format 'yyyy-MM-dd HH:mm'), $commit, $ModDir
	if ($snapshot) { $entry += " Profile snapshot: $snapshot." }
	[IO.File]::AppendAllText($cfg.changelog, "$entry Rollback: install an older commit.`n", (New-Object Text.UTF8Encoding($false)))
}
