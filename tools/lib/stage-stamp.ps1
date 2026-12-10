# Fingerprint of everything tools\stage.ps1 copies into the stage, so tools\install.ps1 can tell the stage is stale.
# stage.ps1 writes it to <stage>\.stage-stamp; install.ps1 recomputes it and refuses on a mismatch.
# Content hashes (not times), so a checkout or a touch doesn't count as a change.
function Get-OsvStageStamp([string]$Root, [string]$Dll) {
	$prefix = [IO.Path]::GetFullPath($Root).TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
	$files = @()
	foreach ($p in "overlay", "data", "packs", "tests\packs", "dll\papyrus", "out\papyrus\Scripts") {
		$d = Join-Path $Root $p
		if (Test-Path $d) { $files += Get-ChildItem -Recurse -File $d }
	}
	foreach ($p in "tools\stage.ps1", "VERSION") {
		$f = Join-Path $Root $p
		if (Test-Path $f) { $files += Get-Item $f }
	}
	$externalDll = $null
	if (Test-Path -LiteralPath $Dll -PathType Leaf) {
		$dllFile = Get-Item -LiteralPath $Dll
		if ($dllFile.FullName.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { $files += $dllFile }
		else { $externalDll = $dllFile }
	}
	$lines = @(
		foreach ($f in ($files | Sort-Object FullName -Unique)) {
			$rel = $f.FullName.Substring($prefix.Length).Replace('\', '/')
			"$rel $((Get-FileHash -Algorithm SHA1 -LiteralPath $f.FullName).Hash)"
		}
		# The configured DLL always stages to the same location. Its content counts even
		# when the output is on another drive, and the machine's path is irrelevant.
		if ($externalDll) { "@external-dll $((Get-FileHash -Algorithm SHA1 -LiteralPath $externalDll.FullName).Hash)" }
	)
	$sha = [Security.Cryptography.SHA1]::Create()
	return ([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes(($lines -join "`n")))) -replace '-', '')
}
