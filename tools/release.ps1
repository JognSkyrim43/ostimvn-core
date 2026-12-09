# Build OStim VN's player file into release\ (docs/release/ has the steps; the Studio and the Jenassa example are
# packed by ostimvn-studio's tools\release.ps1, into the same folder when both get the same -Out):
#   release\OStimVN-<ver>.7z          the player file: the mod with its MCM, no dev material (tools\stage.ps1 -Release)
#   release\SHA256SUMS.txt            every OStimVN-* archive in the folder (so the second script's run lists all)
# The version comes from VERSION. The staged folder must pass tools\privacy-check.js, or nothing is packed.
# Without 7-Zip the player file is a .zip (a warning says so). Nothing is downloaded.
# usage: tools\release.ps1 [-BuildDir <cmake build folder>] [-Build] [-Out <folder>]
param(
	[string]$BuildDir = "",
	[switch]$Build,
	[string]$Out = (Join-Path $PSScriptRoot "..\release")
)
$ErrorActionPreference = "Stop"
. (Join-Path $PSScriptRoot "config.ps1"); $cfg = Get-OsvConfig
$root = $cfg.root
if (-not $BuildDir) { $BuildDir = $cfg.buildOut }
$version = (Get-Content -Raw $cfg.versionFile).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$') { throw "VERSION is not a version: '$version'" }
$work = Join-Path $root "out\release"
if (Test-Path $work) { Remove-Item -Recurse -Force $work }
New-Item -ItemType Directory -Force $work, $Out | Out-Null
$Out = (Resolve-Path $Out).Path

if ($Build) {
	$env:OSV_OUT = $BuildDir
	cmd /c "`"$(Join-Path $root 'dll\build.cmd')`""
	if ($LASTEXITCODE) { throw "build failed" }
}
$dll = Join-Path $BuildDir "OStimVN.dll"
if (-not (Test-Path $dll)) { throw "not built: $dll" }
# the DLL has no Windows version resource; CMakeLists.txt compiles VERSION in as OSV_VERSION_STRING (a NUL-ended literal)
$bytes = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($dll))
if (-not $bytes.Contains("`0$version`0")) { throw "OStimVN.dll was not built from VERSION $version : rebuild" }

# 1. the player file (the scene asset index is git-ignored: generate it on your PC first, docs/development.md)
if (-not (Test-Path (Join-Path $root "data\OStimVN\scene-assets.json"))) {
	throw "no data\OStimVN\scene-assets.json: run python tools\check-scene-assets.py --generate data\OStimVN\scene-assets.json first"
}
$player = Join-Path $work "OStimVN-$version"
& (Join-Path $PSScriptRoot "stage.ps1") -BuildDir $BuildDir -Out $player -Release
$leaks = Get-ChildItem -Recurse $player | Where-Object { $_.Name -match '\.pdb$|^test\.js$|^(ostimnet-scenes|scene-tables)\.json$' -or $_.FullName -match '\\views\\OStimVN\\dev\\' }
if ($leaks) { throw "dev files in the player file: $($leaks.FullName -join ', ')" }

# 2. no personal or machine data in what ships
node (Join-Path $root "tools\privacy-check.js") --no-tracked --dir $player
if ($LASTEXITCODE) { throw "privacy check failed on the staged release: nothing packed" }

# 3. archives (entries in a fixed order with the commit's time, so a commit packs the same bytes again)
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$stamp = (cmd /c "git -C `"$root`" log -1 --format=%cI 2>nul")
$time = if ($stamp) { [DateTimeOffset]::Parse($stamp) } else { [DateTimeOffset]::Now }
function New-Zip([string]$dir, [string]$zip) {
	if (Test-Path $zip) { Remove-Item $zip }
	$fs = [IO.File]::Open($zip, [IO.FileMode]::CreateNew)
	$za = New-Object IO.Compression.ZipArchive($fs, [IO.Compression.ZipArchiveMode]::Create)
	try {
		$base = (Resolve-Path $dir).Path.TrimEnd('\') + '\'
		Get-ChildItem -Recurse -File $dir | Sort-Object FullName | ForEach-Object {
			$name = $_.FullName.Substring($base.Length).Replace('\', '/')
			$e = $za.CreateEntry($name, [IO.Compression.CompressionLevel]::Optimal)
			$e.LastWriteTime = $time
			$w = $e.Open(); $r = [IO.File]::OpenRead($_.FullName)
			try { $r.CopyTo($w) } finally { $r.Dispose(); $w.Dispose() }
		}
	} finally { $za.Dispose(); $fs.Dispose() }
}
$sevenZip = (Get-Command 7z.exe -ErrorAction SilentlyContinue).Source
if (-not $sevenZip) { foreach ($c in "$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") { if (Test-Path $c) { $sevenZip = $c } } }
# only the player file's own archives: the Studio's release script packs the others into the same folder
Get-ChildItem $Out -File | Where-Object { $_.Name -match '^OStimVN-\d' } | Remove-Item
# a mod archive (its folder's contents at the root): .7z with 7-Zip, else .zip
function New-ModArchive([string]$dir, [string]$name) {
	if ($sevenZip) {
		$archive = Join-Path $Out "$name.7z"
		Push-Location $dir
		try { & $sevenZip a -t7z -mx=9 -bd $archive * | Out-Null; if ($LASTEXITCODE) { throw "7-Zip failed" } } finally { Pop-Location }
	} else {
		$archive = Join-Path $Out "$name.zip"
		New-Zip $dir $archive
	}
}
if (-not $sevenZip) { Write-Warning "7-Zip is not installed: the mod files are .zip for now; plan.md wants .7z" }
New-ModArchive $player "OStimVN-$version"

$sums = Get-ChildItem $Out -File | Where-Object { $_.Name -like "OStimVN-*" } | Sort-Object Name | ForEach-Object {
	"{0}  {1}" -f (Get-FileHash -Algorithm SHA256 $_.FullName).Hash.ToLower(), $_.Name
}
[IO.File]::WriteAllLines((Join-Path $Out "SHA256SUMS.txt"), [string[]]$sums)
Get-ChildItem $Out -File | Where-Object { $_.Name -like "OStimVN-*" -or $_.Name -eq "SHA256SUMS.txt" } | ForEach-Object { Write-Host ("{0,-36} {1,12:N0} bytes" -f $_.Name, $_.Length) }
Write-Host "RELEASE $version -> $Out"
