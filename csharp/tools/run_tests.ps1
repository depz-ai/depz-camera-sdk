# SPDX-License-Identifier: Apache-2.0
# The C# binding's tests on Windows (x64, ARM64): the native SDK built here with MSVC (Ninja, the closed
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

# MSVC's environment for this machine (vcvars64, vcvarsarm64) into this session
$arm = $env:PROCESSOR_ARCHITECTURE -eq 'ARM64'
$vcvars = if ($arm) { 'vcvarsarm64.bat' } else { 'vcvars64.bat' }
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
cmd /c "`"$vs\VC\Auxiliary\Build\$vcvars`" >nul && set" | ForEach-Object {
  if ($_ -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
}

$dotnetDir = if ($env:DEPZ_DOTNET_DIR) { $env:DEPZ_DOTNET_DIR } else { Join-Path $env:LOCALAPPDATA 'depz-dotnet' }
$haveSdk = (Test-Path "$dotnetDir\dotnet.exe") -and ((& "$dotnetDir\dotnet.exe" --list-sdks) -match '^8\.')
if (-not $haveSdk) {
  Invoke-WebRequest https://dot.net/v1/dotnet-install.ps1 -OutFile "$out\dotnet-install.ps1" -UseBasicParsing
  & "$out\dotnet-install.ps1" -Channel 8.0 -Architecture $(if ($arm) { 'arm64' } else { 'x64' }) -InstallDir $dotnetDir -NoPath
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
# The machine the vectors assume: no NVIDIA GPU (-1: an empty value would remove the variable).
$env:CUDA_VISIBLE_DEVICES = '-1'
# No test reaches a site (the repository's conftest.py, the native ctest's environment): the
# calibration web off, the native HTTP client held to this machine - unless DEPZ_TESTS_MAY_STORE=1.
if ($env:DEPZ_TESTS_MAY_STORE -ne "1") {
  $env:DEPZ_CALIBRATION_WEB = "off"; $env:DEPZ_CALIBRATION_CACHE = "off"; $env:DEPZ_CORRECTION_LOCAL_COPY = "off"; $env:DEPZ_CORRECTION_STORE = "off"; $env:DEPZ_TEST_LOOPBACK_ONLY = "1"
}

Run dotnet build "$here\src\Depz.Camera.Sdk\Depz.Camera.Sdk.csproj" -c Release
$examples = Join-Path $out 'examples'
foreach ($e in 'ListCameras', 'DepthToDisk', 'CustomStage') {
  Run dotnet build "$here\examples\$e\$e.csproj" -c Release "-p:DepzNativeDir=$native" -o "$examples\$e"
}
$env:DEPZ_EXAMPLES_DIR = $examples
# Every xunit run below is watched by the test platform's blame collector: a test host that
# crashes (an abort, a fault in native code) leaves a full dump and the names of the tests that
# were running, a test that hangs past DEPZ_TEST_HANG_TIMEOUT (default 10m) the same, then is
# ended. The files go to a fresh folder under TEMP (a gate's own folder), kept only when the run
# failed: the failure's message names the folder and its files. DEPZ_TEST_DUMP_TYPE: full (the
# default) or mini.
$blameRoot = Join-Path ([IO.Path]::GetTempPath()) ('depz-csharp-blame-' + [Guid]::NewGuid().ToString('N').Substring(0, 12))
New-Item -ItemType Directory -Force $blameRoot | Out-Null
function RunTest([string]$name) {
  $dir = Join-Path $blameRoot $name
  $hang = if ($env:DEPZ_TEST_HANG_TIMEOUT) { $env:DEPZ_TEST_HANG_TIMEOUT } else { '10m' }
  $dumpType = if ($env:DEPZ_TEST_DUMP_TYPE) { $env:DEPZ_TEST_DUMP_TYPE } else { 'full' }
  & dotnet test @args --blame-crash --blame-crash-dump-type $dumpType --blame-hang-timeout $hang --blame-hang-dump-type $dumpType --results-directory $dir
  $rc = $LASTEXITCODE
  if ($rc -ne 0) {
    Write-Host "run_tests: dotnet test ($name) failed with $rc; the blame files are kept in ${dir}:"
    Get-ChildItem -Recurse -File $dir -ErrorAction SilentlyContinue | ForEach-Object { Write-Host "  $($_.FullName)" }
    throw "dotnet test ($name) exited with $rc"
  }
  Remove-Item -Recurse -Force $dir -ErrorAction SilentlyContinue
}

# the main run leaves out the stand-in camera's classes (each needs its own process: below)
$filter = if ($args.Count -eq 0) { @('--filter', 'Category!=StandIn&Category!=StoredCorrection&Category!=Exposure') } else { @() }
RunTest main "$here\tests\Depz.Camera.Sdk.Tests\Depz.Camera.Sdk.Tests.csproj" -c Release "-p:DepzNativeDir=$native" --logger "console;verbosity=normal" @filter @args
# the stand-in camera's class (StandInCameraTests), in a process started with
# DEPZ_TEST_STAND_IN_CAMERA (TESTS ONLY, the native src/platform/stand_in_camera.hpp)
if ($args.Count -eq 0) {
  $standIn = Join-Path $out 'stand_in.json'
  $mkv = (Join-Path $repo 'contracts\recording\tiny_stereo.mkv') -replace '\\', '/'
  Set-Content -Encoding ascii $standIn ('{"recording": "' + $mkv + '", "controls": true}')
  $saved = @($env:DEPZ_TEST_STAND_IN_CAMERA, $env:DEPZ_TEST_NO_DEVICES, $env:DEPZ_VECTOR_SEEN)
  $env:DEPZ_TEST_STAND_IN_CAMERA = $standIn; $env:DEPZ_TEST_NO_DEVICES = '1'; $env:DEPZ_VECTOR_SEEN = Join-Path $out 'stand-in-seen.txt'
  try {
    RunTest stand-in "$here\tests\Depz.Camera.Sdk.Tests\Depz.Camera.Sdk.Tests.csproj" -c Release "-p:DepzNativeDir=$native" --no-build --logger "console;verbosity=normal" --filter "Category=StandIn"
  } finally {
    $env:DEPZ_TEST_STAND_IN_CAMERA, $env:DEPZ_TEST_NO_DEVICES, $env:DEPZ_VECTOR_SEEN = $saved
  }
}
# a camera's stored correction without a pipeline (StoredCorrectionTests): the stand-in camera of
# a file the class rewrites per case, in a process of its own
if ($args.Count -eq 0) {
  $stored = Join-Path $out 'stored_correction.json'
  Set-Content -Encoding ascii $stored ('{"recording": "' + $mkv + '"}')
  $saved = @($env:DEPZ_TEST_STAND_IN_CAMERA, $env:DEPZ_TEST_NO_DEVICES)
  $env:DEPZ_TEST_STAND_IN_CAMERA = $stored; $env:DEPZ_TEST_NO_DEVICES = '1'
  try {
    RunTest stored-correction "$here\tests\Depz.Camera.Sdk.Tests\Depz.Camera.Sdk.Tests.csproj" -c Release "-p:DepzNativeDir=$native" --no-build --logger "console;verbosity=normal" --filter "Category=StoredCorrection"
  } finally {
    $env:DEPZ_TEST_STAND_IN_CAMERA, $env:DEPZ_TEST_NO_DEVICES = $saved
  }
}

# the settings of the SDK's automatic exposure (ExposureTests): the same way
# (Windows: only that the camera's own automatic runs - the SDK's is not offered there, the others have Linux's steps)
if ($args.Count -eq 0) {
  $exposure = Join-Path $out 'exposure.json'
  Set-Content -Encoding ascii $exposure ('{"recording": "' + $mkv + '"}')
  $saved = @($env:DEPZ_TEST_STAND_IN_CAMERA, $env:DEPZ_TEST_NO_DEVICES)
  $env:DEPZ_TEST_STAND_IN_CAMERA = $exposure; $env:DEPZ_TEST_NO_DEVICES = '1'
  try {
    RunTest exposure "$here\tests\Depz.Camera.Sdk.Tests\Depz.Camera.Sdk.Tests.csproj" -c Release "-p:DepzNativeDir=$native" --no-build --logger "console;verbosity=normal" --filter "FullyQualifiedName~Where_the_camera_runs_its_own_automatic"
  } finally {
    $env:DEPZ_TEST_STAND_IN_CAMERA, $env:DEPZ_TEST_NO_DEVICES = $saved
  }
}

# the blame folder, when every run passed (empty)
if (-not (Get-ChildItem $blameRoot -Force -ErrorAction SilentlyContinue)) { Remove-Item $blameRoot -Force -ErrorAction SilentlyContinue }
