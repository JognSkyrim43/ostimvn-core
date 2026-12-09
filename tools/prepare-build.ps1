# Check that the configured Ninja tree belongs to this checkout before using it.
param([switch]$Clean)

$ErrorActionPreference = "Stop"
$out = [IO.Path]::GetFullPath($env:OSV_OUT)
$repo = Split-Path -Parent $PSScriptRoot
$source = Join-Path $repo "dll"
$comparison = [StringComparison]::OrdinalIgnoreCase

if (-not (Test-Path -LiteralPath $out)) { return }

$reason = $null
if (-not $Clean) {
	$cache = Join-Path $out "CMakeCache.txt"
	$cachedSource = $null
	if (Test-Path -LiteralPath $cache -PathType Leaf) {
		$entry = Select-String -LiteralPath $cache -Pattern '^CMAKE_HOME_DIRECTORY:INTERNAL=(.+)$' -List
		if ($entry) {
			$cachedSource = [IO.Path]::GetFullPath($entry.Matches[0].Groups[1].Value.Replace('/', '\')).TrimEnd('\')
		}
	} elseif (-not (Test-Path -LiteralPath (Join-Path $out "build.ninja"))) {
		return
	}

	if ([string]::Equals($source, $cachedSource, $comparison)) { return }
	$reason = if ($cachedSource) { "CMake cache belongs to $cachedSource" } else { "CMake cache has no source directory" }
}

# Only delete the configured output directory. Protect the checkout and reject directory links.
$directory = Get-Item -LiteralPath $out -Force
$outPrefix = $directory.FullName.TrimEnd('\') + '\'
if (-not $directory.PSIsContainer -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
	$outPrefix -eq ([IO.Path]::GetPathRoot($out).TrimEnd('\') + '\') -or
	($repo + '\').StartsWith($outPrefix, $comparison) -or
	($source + '\').StartsWith($outPrefix, $comparison) -or
	($cachedSource -and ($cachedSource + '\').StartsWith($outPrefix, $comparison))) {
	throw "Cannot clear build output at $out"
}

if ($reason) { Write-Output "Reconfiguring: $reason. Clearing $out." }
[IO.Directory]::Delete($directory.FullName, $true)
