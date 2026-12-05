# SPDX-License-Identifier: Apache-2.0
# The C# binding's tests on Windows (x64): the native SDK built here with MSVC (Ninja, the closed
# part when present) or taken from DEPZ_NATIVE_DIR, the C layout probe (cl), the examples, then
# the xunit tests. The .NET 8 SDK is installed into a user folder when missing (no admin).
#   powershell -NoProfile -ExecutionPolicy Bypass -File packages\depz-camera-sdk-csharp\tools\run_tests.ps1
# DEPZ_NATIVE_DIR: a folder holding depz.dll, depz_inference.dll, depz_depth.dll and depz-engines\.
# DEPZ_CLI: the native SDK's depz.exe (default: the one of the build here), which installs the
# cpu engine pack before the tests.
# DEPZ_NATIVE_DEPS_DIR: the native third-party cache (passed to CMake when set).
$ErrorActionPreference = 'Stop'
$here = (Resolve-Path "$PSScriptRoot\..").Path
$repo = (Resolve-Path "$here\..\..").Path
$out = Join-Path $repo 'build\csharp'
New-Item -ItemType Directory -Force $out | Out-Null

function Run([string]$exe) {
  & $exe @args
  if ($LASTEXITCODE -ne 0) { throw "$exe exited with $LASTEXITCODE" }
}

# MSVC's environment (vcvars64) into this session
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
  if ($_ -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
}

$dotnetDir = if ($env:DEPZ_DOTNET_DIR) { $env:DEPZ_DOTNET_DIR } else { Join-Path $env:LOCALAPPDATA 'depz-dotnet' }
$haveSdk = (Test-Path "$dotnetDir\dotnet.exe") -and ((& "$dotnetDir\dotnet.exe" --list-sdks) -match '^8\.')
if (-not $haveSdk) {
  Invoke-WebRequest https://dot.net/v1/dotnet-install.ps1 -OutFile "$out\dotnet-install.ps1" -UseBasicParsing
  & "$out\dotnet-install.ps1" -Channel 8.0 -InstallDir $dotnetDir -NoPath
}
$env:DOTNET_ROOT = $dotnetDir; $env:PATH = "$dotnetDir;$env:PATH"
$env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'; $env:DOTNET_NOLOGO = '1'
Run dotnet --version

$native = $env:DEPZ_NATIVE_DIR
if (-not $native) {
  $build = Join-Path $repo 'build\native-win'
  $cfg = @('-S', "$repo\packages\depz-camera-sdk-native", '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DDEPZ_WARNINGS_AS_ERRORS=ON')
  if ($env:DEPZ_NATIVE_DEPS_DIR) { $cfg += "-DDEPZ_NATIVE_DEPS_DIR=$env:DEPZ_NATIVE_DEPS_DIR" }
  Run cmake @cfg
  Run cmake --build $build -j ([Environment]::ProcessorCount)
  $native = Join-Path $out 'native'
  New-Item -ItemType Directory -Force "$native\depz-engines" | Out-Null
  foreach ($lib in 'depz', 'depz_inference', 'depz_depth') {
    $dll = Get-ChildItem $build -Recurse -Filter "$lib.dll" | Where-Object { $_.FullName -notmatch '\\_deps\\' } | Select-Object -First 1
    if (-not $dll) { throw "no $lib.dll in $build" }
    Copy-Item $dll.FullName $native -Force
    $engines = Join-Path $dll.DirectoryName 'depz-engines'
    if ($lib -eq 'depz_inference' -and (Test-Path $engines)) { Copy-Item "$engines\*" "$native\depz-engines" -Recurse -Force }
  }
}
Get-ChildItem $native

# the cpu engine pack (onnx-cpu: onnxruntime) through the native SDK's own CLI, as a user installs
# it (the shared engines directory, idempotent): EngineOptionsTests then runs the reference's
# onnx-cpu vectors. A pack that cannot be installed fails nothing here: the test's line
# "engines not on this host: ..." names it.
$cli = $env:DEPZ_CLI
if (-not $cli -and $build -and (Test-Path (Join-Path $build 'depz.exe'))) { $cli = Join-Path $build 'depz.exe' }
if ($cli) {
  & $cli engines install cpu --yes
  if ($LASTEXITCODE -ne 0) { Write-Warning 'the cpu engine pack was not installed' }
} else {
  Write-Warning 'no depz CLI (DEPZ_CLI): the cpu engine pack is not installed'
}

# the C layout of every struct, as the C compiler sees it
Push-Location $out
Run cl /nologo /W4 /I "$repo\contracts\sdk\include" "$here\tests\Depz.Camera.Sdk.Tests\AbiProbe.g.c" /Fe:abi_probe.exe
Pop-Location
& "$out\abi_probe.exe" | Set-Content -Encoding ascii "$out\abi_probe.json"
$env:DEPZ_ABI_PROBE_JSON = "$out\abi_probe.json"; $env:DEPZ_REPO = $repo
# No test reaches a site (the repository's conftest.py, the native ctest's environment): the
# calibration web off, the native HTTP client held to this machine - unless DEPZ_TESTS_MAY_STORE=1.
if ($env:DEPZ_TESTS_MAY_STORE -ne "1") {
  $env:DEPZ_CALIBRATION_API = "off"; $env:DEPZ_CORRECTION_STORE = "off"; $env:DEPZ_TEST_LOOPBACK_ONLY = "1"
}

Run dotnet build "$here\src\Depz.Camera.Sdk\Depz.Camera.Sdk.csproj" -c Release
$examples = Join-Path $out 'examples'
foreach ($e in 'ListCameras', 'DepthToDisk', 'CustomStage') {
  Run dotnet build "$here\examples\$e\$e.csproj" -c Release "-p:DepzNativeDir=$native" -o "$examples\$e"
}
$env:DEPZ_EXAMPLES_DIR = $examples
Run dotnet test "$here\tests\Depz.Camera.Sdk.Tests\Depz.Camera.Sdk.Tests.csproj" -c Release "-p:DepzNativeDir=$native" --logger "console;verbosity=normal" @args
