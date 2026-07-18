[CmdletBinding()]
param(
    [string] $PluginPath,
    [string] $SdkRoot,
    [string] $ValidatorPath,
    [string] $TestHostPath,
    [string] $ToolBuildDir,
    [string] $ReportPath,
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo')]
    [string] $Configuration = 'Release',
    [switch] $BuildPlugin,
    [switch] $SkipTestHost
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

function Resolve-ExistingPath {
    param([string[]] $Candidates)

    foreach ($candidate in $Candidates) {
        if (-not [string]::IsNullOrWhiteSpace($candidate) -and
            (Test-Path -LiteralPath $candidate)) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }
    return $null
}

function Invoke-CMake {
    param([string[]] $Arguments)

    & cmake @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "CMake failed with exit code $LASTEXITCODE."
    }
}

$defaultPlugin = Join-Path $repoRoot "build\vst3\NatAmbio_artefacts\$Configuration\VST3\NatAmbio.vst3"
if ([string]::IsNullOrWhiteSpace($PluginPath)) {
    $PluginPath = $defaultPlugin
}

if ($BuildPlugin -or -not (Test-Path -LiteralPath $PluginPath)) {
    Write-Host "Building NatAmbio VST3 ($Configuration)..."
    Invoke-CMake @('--build', (Join-Path $repoRoot 'build\vst3'), '--config',
        $Configuration, '--target', 'NatAmbio_VST3', '--parallel', '4')
}

$PluginPath = Resolve-ExistingPath @($PluginPath)
if (-not $PluginPath) {
    throw "NatAmbio VST3 bundle was not found. Expected: $defaultPlugin"
}

if ([string]::IsNullOrWhiteSpace($SdkRoot)) {
    $SdkRoot = $env:STEINBERG_VST3_SDK
}
$SdkRoot = Resolve-ExistingPath @(
    $SdkRoot,
    (Join-Path $repoRoot 'build\steinberg-vst3sdk'),
    (Join-Path $repoRoot 'build\steinberg-vst3sdk-package\VST_SDK\vst3sdk')
)

if ([string]::IsNullOrWhiteSpace($ToolBuildDir)) {
    $ToolBuildDir = Join-Path $repoRoot 'build\steinberg-vst3sdk-vs'
}

if ([string]::IsNullOrWhiteSpace($ValidatorPath)) {
    $ValidatorPath = Resolve-ExistingPath @(
        $env:STEINBERG_VST3_VALIDATOR,
        (Join-Path $repoRoot "build\steinberg-vst3sdk-vs\bin\$Configuration\validator.exe")
    )
}

if (-not $ValidatorPath -and $SdkRoot) {
    $validatorSource = Join-Path $SdkRoot 'public.sdk\samples\vst-hosting\validator\CMakeLists.txt'
    if (Test-Path -LiteralPath $validatorSource) {
        if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
            throw 'CMake is required to build the Steinberg Validator.'
        }

        if (-not (Test-Path -LiteralPath (Join-Path $ToolBuildDir 'CMakeCache.txt'))) {
            Invoke-CMake @(
                '-S', $SdkRoot,
                '-B', $ToolBuildDir,
                '-G', 'Visual Studio 17 2022',
                '-A', 'x64',
                '-DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF',
                '-DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=ON',
                '-DSMTG_ENABLE_VSTGUI_SUPPORT=OFF',
                '-DSMTG_RUN_VST_VALIDATOR=OFF'
            )
        }

        Invoke-CMake @('--build', $ToolBuildDir, '--config', $Configuration,
            '--target', 'validator', '--parallel', '4')
        $ValidatorPath = Resolve-ExistingPath @(
            (Join-Path $ToolBuildDir "bin\$Configuration\validator.exe")
        )
    }
}

if (-not $ValidatorPath) {
    throw 'Steinberg Validator not found. Provide -SdkRoot or -ValidatorPath.'
}

if ([string]::IsNullOrWhiteSpace($ReportPath)) {
    $reportDirectory = Join-Path $repoRoot 'Tests\reports\steinberg'
    $ReportPath = Join-Path $reportDirectory "validator-$Configuration.txt"
}
else {
    $reportDirectory = Split-Path -Parent $ReportPath
}
if ($reportDirectory) {
    New-Item -ItemType Directory -Path $reportDirectory -Force | Out-Null
}

Write-Host "Running Steinberg VST3 Validator: $PluginPath"
$validatorOutput = @(& $ValidatorPath $PluginPath 2>&1)
$validatorExitCode = $LASTEXITCODE
$validatorOutput | Tee-Object -FilePath $ReportPath
if ($validatorExitCode -ne 0) {
    throw "Steinberg Validator failed with exit code $validatorExitCode. See $ReportPath"
}
if (-not ($validatorOutput -match 'Result:\s+\d+ tests passed,\s+0 tests failed')) {
    throw "Steinberg Validator did not report a zero-failure result. See $ReportPath"
}
Write-Host "Steinberg Validator passed. Report: $ReportPath" -ForegroundColor Green

if ($SkipTestHost) {
    exit 0
}

if ([string]::IsNullOrWhiteSpace($TestHostPath)) {
    $TestHostPath = $env:STEINBERG_VST3_TEST_HOST
}
$TestHostPath = Resolve-ExistingPath @(
    $TestHostPath,
    'C:\Program Files\Steinberg\VST3PluginTestHost\VST3PluginTestHost.exe',
    'C:\Program Files\Steinberg\VST3PluginTestHost\VST3PluginTestHost_x64.exe'
)
if (-not $TestHostPath) {
    throw 'VST3PluginTestHost not found. Provide -TestHostPath or use -SkipTestHost.'
}

$pluginFolder = Split-Path -Parent $PluginPath
Start-Process -FilePath $TestHostPath -ArgumentList @('--pluginfolder', $pluginFolder) | Out-Null
Write-Host 'In VST3PluginTestHost: View -> Open Plug-in Unit Tests Window -> select NatAmbio -> Run All.'
