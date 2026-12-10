# Fingerprint of everything tools\stage.ps1 copies into the stage, so tools\install.ps1 can tell the stage is stale.
# stage.ps1 writes it to <stage>\.stage-stamp; install.ps1 recomputes it and refuses on a mismatch.
# Content hashes (not times), so a checkout or a touch doesn't count as a change.
function Get-OsvStageStamp([string]$Root, [string]$Dll) {
	$files = @()
	foreach ($p in "overlay", "data", "packs", "tests\packs", "dll\papyrus", "out\papyrus\Scripts") {
		$d = Join-Path $Root $p
		if (Test-Path $d) { $files += Get-ChildItem -Recurse -File $d }
	}
	foreach ($p in "tools\stage.ps1", "VERSION") {
		$f = Join-Path $Root $p
		if (Test-Path $f) { $files += Get-Item $f }
	}
	if (Test-Path $Dll) { $files += Get-Item $Dll }
	$lines = foreach ($f in ($files | Sort-Object FullName -Unique)) {
		$rel = $f.FullName.Substring($Root.Length).TrimStart('\', '/').Replace('\', '/')
		"$rel $((Get-FileHash -Algorithm SHA1 $f.FullName).Hash)"
	}
	$sha = [Security.Cryptography.SHA1]::Create()
	return ([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes(($lines -join "`n")))) -replace '-', '')
}
