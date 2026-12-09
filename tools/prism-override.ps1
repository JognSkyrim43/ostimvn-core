# Make the MO2 mod "OStim Prism - hides for OStim VN (Claude)": a copy of the installed OStimPrism.ini with
# OStimVNMenu added to [UIBehaviour] TrackedMenus, so OStim Prism hides while the OStim VN overlay owns the scene
# (OStimVN.dll opens that invisible menu; the "OStim UI" key closes it). OStim Prism's own folder is not touched.
# Run it again after OStim Prism updates. Enabling the mod (above OStim Prism) is a separate step.
# OStim VN's cursor key (CursorKey, default Left Alt = 56) is Prism's ToggleFocus key too. While the overlay owns the
# scene, OStimVN.dll takes the key out of the game's input before the event sinks (Prism reads keys through one), so
# Prism should not see it; after the player switches to OStim's own interface the key is left to Prism. If Prism still
# reacts while hidden, -ToggleFocus <code> sets Prism's key in the copy (0 = Prism's focus key off, or another key).
# usage: tools\prism-override.ps1 [-Mods <MO2 mods folder>] [-ToggleFocus <key code>]   (-Mods defaults to the machine
# config: env vars or local.config.json, see tools\config.ps1)
param([string]$Mods = "", [string]$ToggleFocus = "")
$ErrorActionPreference = "Stop"
if (-not $Mods) {
	. (Join-Path $PSScriptRoot "config.ps1"); $Mods = (Get-OsvConfig).mods
	if (-not $Mods) { throw "no MO2 instance configured: set `"mo2`" in local.config.json (or OSV_MO2), or pass -Mods" }
}
$src = Join-Path $Mods "OStim Prism\SKSE\Plugins\OStimPrism.ini"
if (-not (Test-Path $src)) { throw "OStim Prism's ini not found: $src" }
$modDir = Join-Path $Mods "OStim Prism - hides for OStim VN (Claude)"
$dst = Join-Path $modDir "SKSE\Plugins\OStimPrism.ini"
New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null

$found = $false
$lines = Get-Content $src | ForEach-Object {
	if ($ToggleFocus -ne "" -and $_ -match '^\s*ToggleFocus\s*=') {
		"ToggleFocus = $ToggleFocus"
	} elseif ($_ -match '^\s*TrackedMenus\s*=') {
		$found = $true
		if ($_ -match 'OStimVNMenu') { $_ } else { $_.TrimEnd() + ", OStimVNMenu" }
	} else { $_ }
}
if (-not $found) { throw "no active TrackedMenus line in $src" }
$header = "; OStim VN (Claude): OStim Prism's ini with OStimVNMenu added to TrackedMenus (tools\prism-override.ps1). Made from $src."
@($header) + $lines | Set-Content -Encoding utf8 $dst
$meta = Join-Path $modDir "meta.ini"
if (-not (Test-Path $meta)) {
	"[General]`r`ngameName=SkyrimSE`r`nmodid=0`r`nversion=1`r`ninstalled=true`r`ncomments=OStim Prism hides while the OStim VN overlay shows. Made by OStim VN's tools\prism-override.ps1.`r`n" | Set-Content -Encoding utf8 $meta
}
Write-Host "WROTE $dst"
Select-String -Path $dst -Pattern '^\s*(TrackedMenus|ToggleFocus)\s*=' | ForEach-Object { Write-Host $_.Line }
