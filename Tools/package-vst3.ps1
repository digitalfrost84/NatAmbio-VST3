param(
    [string] $Configuration = "Release",
    [string] $Version = "2026.11.29",
    [string] $BuildDirectory = "build\vst3"
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
if ($Version -notmatch '^\d{4}\.\d{1,2}\.\d{1,2}(?:\.\d+)?(?:-[0-9A-Za-z.-]+)?$') {
    throw "Invalid date-based release version: $Version"
}
$binaryVersion = ($Version -split '-', 2)[0]
$bundle = Join-Path $repoRoot "$BuildDirectory\NatAmbio_artefacts\$Configuration\VST3\NatAmbio.vst3"
$dist = Join-Path $repoRoot "dist"
$stage = Join-Path $dist "NatAmbio-VST3-$Version-win64"
$archive = "$stage.zip"

$distRoot = [System.IO.Path]::GetFullPath($dist).TrimEnd([System.IO.Path]::DirectorySeparatorChar)
$stageRoot = [System.IO.Path]::GetFullPath($stage)
if (!$stageRoot.StartsWith("$distRoot$([System.IO.Path]::DirectorySeparatorChar)",
                           [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Refusing to stage outside the repository dist directory: $stageRoot"
}

if (!(Test-Path -LiteralPath $bundle)) {
    throw "Missing VST3 bundle. Run cmake --preset vst3 and cmake --build --preset vst3 first."
}

$pluginBinary = Join-Path $bundle "Contents\x86_64-win\NatAmbio.vst3"
if (!(Test-Path -LiteralPath $pluginBinary -PathType Leaf)) {
    throw "Missing Windows VST3 binary: $pluginBinary"
}
$versionInfo = (Get-Item -LiteralPath $pluginBinary).VersionInfo
if ($versionInfo.FileVersion -ne $binaryVersion -or $versionInfo.ProductVersion -ne $binaryVersion) {
    throw "Windows version resource does not match release $binaryVersion (FileVersion=$($versionInfo.FileVersion), ProductVersion=$($versionInfo.ProductVersion)). Reconfigure or regenerate the VST3 build before packaging."
}

if (Test-Path -LiteralPath $stage) {
    Remove-Item -LiteralPath $stage -Recurse -Force
}
if (Test-Path -LiteralPath $archive) {
    Remove-Item -LiteralPath $archive -Force
}

New-Item -ItemType Directory -Path $stage -Force | Out-Null
Copy-Item -LiteralPath $bundle -Destination $stage -Recurse
Copy-Item -LiteralPath (Join-Path $repoRoot "LICENSE") -Destination $stage
Copy-Item -LiteralPath (Join-Path $repoRoot "LICENSES") -Destination $stage -Recurse
Copy-Item -LiteralPath (Join-Path $repoRoot "README.md") -Destination $stage
New-Item -ItemType Directory -Path (Join-Path $stage "Assets\Fonts") -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $stage "Assets\Screenshots") -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $repoRoot "Assets\Fonts\Inter-LICENSE.txt") -Destination (Join-Path $stage "Assets\Fonts")
Copy-Item -LiteralPath (Join-Path $repoRoot "Assets\Fonts\Recursive-LICENSE.txt") -Destination (Join-Path $stage "Assets\Fonts")
Copy-Item -LiteralPath (Join-Path $repoRoot "Assets\Screenshots\natambio-asym.png") -Destination (Join-Path $stage "Assets\Screenshots")
Copy-Item -LiteralPath (Join-Path $repoRoot "Assets\Screenshots\natambio-expanded.png") -Destination (Join-Path $stage "Assets\Screenshots")
Copy-Item -LiteralPath (Join-Path $repoRoot "Assets\Screenshots\natambio-vst3.png") -Destination (Join-Path $stage "Assets\Screenshots")
Copy-Item -LiteralPath (Join-Path $repoRoot "docs") -Destination (Join-Path $stage "docs") -Recurse

Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $archive -Force
$hash = Get-FileHash -Algorithm SHA256 -LiteralPath $archive
"$($hash.Hash)  $(Split-Path -Leaf $archive)" |
    Set-Content -LiteralPath (Join-Path $dist "SHA256SUMS.txt") -Encoding ASCII

Write-Host "Created $archive"
