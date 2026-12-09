# Fetches CommonLibSSE-NG into extern\commonlibsse-ng for the DLL build, fast and small:
# CommonLib at the pinned commit only (depth 1), and from OpenVR only what the build uses (headers\ and
# lib\win64\openvr_api.lib), not Valve's whole repo with its binaries.
# The submodule is "update = none" in .gitmodules, so clones and worktrees skip it; only the DLL build needs it.
# Not needed if local.config.json's "commonlib" points at a CommonLib checkout of your own.
#   powershell -ExecutionPolicy Bypass -File tools\get-commonlib.ps1
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
function Invoke-Git { & git @args; if ($LASTEXITCODE) { throw "git $args failed" } }

$path = "extern/commonlibsse-ng"
Invoke-Git -c "submodule.$path.update=checkout" submodule update --init --depth 1 -- $path

# OpenVR: the pinned commit, sparse (headers + the import lib), blobs fetched only for those paths
$vr = "$path/extern/openvr"
$sha = ((git -C $path ls-tree HEAD extern/openvr) -split "\s+")[2]
if (-not $sha) { throw "no OpenVR gitlink in $path" }
if (-not (Test-Path "$vr/headers/openvr.h") -or ((git -C $vr rev-parse HEAD 2>$null) -ne $sha)) {
	if (Test-Path $vr) { Remove-Item -Recurse -Force $vr }
	New-Item -ItemType Directory $vr | Out-Null
	Invoke-Git -C $vr init -q
	Invoke-Git -C $vr remote add origin https://github.com/ValveSoftware/openvr.git
	Invoke-Git -C $vr sparse-checkout set --no-cone /headers/ /lib/win64/openvr_api.lib
	Invoke-Git -C $vr fetch -q --depth 1 --filter=blob:none origin $sha
	Invoke-Git -C $vr checkout -q FETCH_HEAD
}
"CommonLibSSE-NG ready in $path (OpenVR headers and lib only)"
