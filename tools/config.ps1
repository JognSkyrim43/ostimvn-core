# Machine-local paths for the OStim VN core tools (PowerShell side). Same rules as tools/lib/config.js: environment
# variables first, then the git-ignored local.config.json at the repo root (else the one a folder up; copy
# local.config.example.json), then defaults.
#   . (Join-Path $PSScriptRoot "config.ps1"); $cfg = Get-OsvConfig      # in a script
#   powershell -File tools\config.ps1                                    # print the resolved values
#   powershell -File tools\config.ps1 -Emit cmd                          # `set "OSV_...=..."` lines (dll\build.cmd)
# Keys and env vars: see local.config.example.json. dll/CMakeLists.txt reads the build keys itself.
param([string]$Emit = "")

function Get-OsvConfig {
	$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
	$file = if ($env:OSV_CONFIG) { $env:OSV_CONFIG } else { Join-Path $root "local.config.json" }
	if (-not $env:OSV_CONFIG -and -not (Test-Path $file)) { $file = Join-Path (Split-Path -Parent $root) "local.config.json" }
	$f = $null
	if (Test-Path $file) {
		try { $f = Get-Content -Raw -Encoding utf8 $file | ConvertFrom-Json } catch { throw "${file}: not valid JSON ($_)" }
	}
	function pick([string]$envName, [string]$key) {
		$v = [Environment]::GetEnvironmentVariable($envName)
		if ($v) { return $v }
		if ($f -and ($f.PSObject.Properties.Name -contains $key) -and $f.$key -is [string] -and $f.$key) { return $f.$key }
		return $null
	}
	function under([string]$base, [string[]]$parts) {
		if (-not $base) { return $null }
		$p = $base
		foreach ($x in $parts) { $p = Join-Path $p $x }
		return $p
	}
	$c = [ordered]@{ root = $root }
	# VERSION, LICENSE and LICENSE-EXCEPTIONS.md at the repo root (else the folder above)
	foreach ($n in @("VERSION", "LICENSE")) {
		$own = Join-Path $root $n
		$c[$n.ToLower() + "File"] = if (Test-Path $own) { $own } else { Join-Path (Split-Path -Parent $root) $n }
	}
	$c.exceptionsFile = if (Test-Path (Join-Path $root "LICENSE-EXCEPTIONS.md")) { Join-Path $root "LICENSE-EXCEPTIONS.md" } else { Join-Path (Split-Path -Parent $root) "LICENSE-EXCEPTIONS.md" }
	$c.mo2 = pick "OSV_MO2" "mo2"
	$c.profile = pick "OSV_PROFILE" "profile"
	$c.gameRoot = pick "OSV_GAME_ROOT" "gameRoot"
	$c.mods = pick "MO2_MODS" "mods"; if (-not $c.mods) { $c.mods = under $c.mo2 @("mods") }
	$c.modlist = pick "MO2_MODLIST" "modlist"
	if (-not $c.modlist -and $c.mo2 -and $c.profile) { $c.modlist = under $c.mo2 @("profiles", $c.profile, "modlist.txt") }
	$c.ostimScenes = pick "OSTIM_SCENES" "ostimScenes"
	if (-not $c.ostimScenes) { $c.ostimScenes = under $c.mods @("OStim Standalone", "SKSE", "Plugins", "OStim", "scenes") }
	$c.skeleton = pick "OSV_SKELETON" "skeleton"
	if (-not $c.skeleton) { $c.skeleton = under $c.mods @("XP32 Maximum Skeleton Special Extended - XPMSSE", "meshes", "actors", "character", "character assets", "skeleton.hkx") }
	$c.logDir = pick "OSV_LOG_DIR" "logDir"
	if (-not $c.logDir) { $c.logDir = Join-Path ([Environment]::GetFolderPath("MyDocuments")) "My Games\Skyrim Special Edition\SKSE" }
	$c.installMod = pick "OSV_INSTALL_MOD" "installMod"; if (-not $c.installMod) { $c.installMod = "OStim VN" }
	$c.backups = pick "OSV_BACKUPS" "backups"
	$c.changelog = pick "OSV_CHANGELOG" "changelog"
	# build (dll\build.cmd, dll\CMakeLists.txt)
	$c.buildDir = pick "OSV_BUILD" "buildDir"
	$c.commonlib = pick "OSV_COMMONLIB" "commonlib"
	if (-not $c.commonlib) { $c.commonlib = if ($c.buildDir) { under $c.buildDir @("commonlibsse-ng") } else { Join-Path $root "extern\commonlibsse-ng" } }
	$c.magelightInclude = pick "OSV_MAGELIGHT" "magelightInclude"
	if (-not $c.magelightInclude) { $c.magelightInclude = Join-Path $root "extern\magelight" }
	$c.vcpkgRoot = pick "OSV_VCPKG_ROOT" "vcpkgRoot"
	$c.vcpkgInstalled = pick "OSV_VCPKG_INSTALLED" "vcpkgInstalled"
	if (-not $c.vcpkgInstalled -and $c.buildDir) { $c.vcpkgInstalled = under $c.buildDir @("vcpkg_installed") }
	$c.hde64Src = pick "OSV_HDE64_SRC" "hde64Src"
	$c.buildOut = pick "OSV_OUT" "buildOut"
	if (-not $c.buildOut) { $c.buildOut = if ($c.buildDir) { under $c.buildDir @("build-ostimvn") } else { Join-Path $root "out\build" } }
	$c.vsDevCmd = pick "OSV_VSDEVCMD" "vsDevCmd"
	if (-not $c.vsDevCmd) {
		$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
		if (Test-Path $vswhere) {
			$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
			if ($vs) { $c.vsDevCmd = Join-Path $vs "Common7\Tools\VsDevCmd.bat" }
		}
	}
	$off = [Environment]::GetEnvironmentVariable("OSV_OFFLINE")
	$c.offline = if ($off) { $off -match '^(1|true|on|yes)$' } elseif ($f -and $f.offline) { [bool]$f.offline } else { $false }
	return $c
}

if ($MyInvocation.InvocationName -ne ".") {
	$cfg = Get-OsvConfig
	if ($Emit -eq "cmd") {
		# only what build.cmd needs before CMake runs; CMakeLists.txt resolves the rest the same way
		if ($cfg.vsDevCmd) { "set `"OSV_VSDEVCMD=$($cfg.vsDevCmd)`"" }
		"set `"OSV_OUT=$($cfg.buildOut)`""
	} else {
		$cfg.GetEnumerator() | ForEach-Object { "{0,-17} {1}" -f $_.Key, $_.Value }
	}
}
