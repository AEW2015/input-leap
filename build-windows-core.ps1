# Build and test an isolated x64 Release client, server and daemon.
# Run from an x64 Visual Studio developer shell. Does not install a service.
[CmdletBinding()]
param(
    [string]$OpenSSLRoot,
    [switch]$RunLoopbackTests,
    [ValidateRange(1, 64)][int]$Jobs = 6
)

$ErrorActionPreference = 'Stop'
$out = Join-Path $PSScriptRoot 'out'
$build = Join-Path $out 'windows-core'
$version = '3.5.10'

function Invoke-BuildTool {
    param([string]$Tool, [string[]]$Arguments)
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool failed with exit code $LASTEXITCODE" }
}

function Expand-BuildDependency {
    param($Url, $Hash, $Destination, $Member)
    $archive = Join-Path $out ($Url.Split('/')[-1])
    if (!(Test-Path -LiteralPath $archive)) {
        Invoke-BuildTool curl.exe @('-fLsS', '--retry', '2', $Url, '-o', "$archive.partial")
        Move-Item -LiteralPath "$archive.partial" -Destination $archive
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $Hash) {
        throw "SHA256 mismatch for $archive"
    }
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $tarArgs = @('-xf', $archive, '-C', $Destination)
    if ($Member) { $tarArgs += $Member }
    Invoke-BuildTool tar.exe $tarArgs
}

function Build-StaticOpenSSL {
    $perl = Join-Path $out 'perl'
    $jom = Join-Path $out 'jom'
    Expand-BuildDependency 'https://github.com/StrawberryPerl/Perl-Dist-Strawberry/releases/download/SP_54232_64bit/strawberry-perl-5.42.3.2-64bit-portable.zip' `
        '102f1c85d0b12e3e03931e07bf755a12d556726fac2f1a5f18f64f09f74f1cca' $perl 'perl'
    Expand-BuildDependency 'https://www.nasm.us/pub/nasm/releasebuilds/3.01/win64/nasm-3.01-win64.zip' `
        'e0ba5157007abc7b1a65118a96657a961ddf55f7e3f632ee035366dfce039ca4' $out
    Expand-BuildDependency 'https://download.qt.io/official_releases/jom/jom_1_1_4.zip' `
        'd533c1ef49214229681e90196ed2094691e8c4a0a0bef0b2c901debcb562682b' $jom
    Expand-BuildDependency "https://github.com/openssl/openssl/releases/download/openssl-$version/openssl-$version.tar.gz" `
        '809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03' $out

    $oldPath, $oldCL, $oldLocale = $env:PATH, $env:_CL_, $env:LC_ALL
    Push-Location (Join-Path $out "openssl-$version")
    try {
        $env:PATH = "$perl\perl\bin;$out\nasm-3.01;$jom;$oldPath"
        $env:LC_ALL = 'C'
        Invoke-BuildTool perl.exe @('Configure', 'VC-WIN64A', 'no-shared', 'no-tests',
            "--prefix=$OpenSSLRoot", "--openssldir=$OpenSSLRoot\ssl", '--libdir=lib')
        # Match the application's dynamic CRT and avoid a shared compiler PDB.
        $env:_CL_ = '/MD /Z7'
        Invoke-BuildTool nmake.exe @('/nologo', 'build_generated')
        Invoke-BuildTool jom.exe @("-j$Jobs", '/nologo', 'build_libs')
        Invoke-BuildTool nmake.exe @('/nologo', 'install_dev')
    } finally {
        Pop-Location
        $env:PATH, $env:_CL_, $env:LC_ALL = $oldPath, $oldCL, $oldLocale
    }
}

if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64' -or !(Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    throw 'Run from the x64 Native Tools Command Prompt for Visual Studio.'
}
foreach ($tool in 'cmake.exe', 'ctest.exe', 'ninja.exe', 'git.exe') {
    Get-Command $tool | Out-Null
}
$cmakeVersion = (cmake.exe --version)[0]
if ($cmakeVersion -notmatch 'version (\d+\.\d+)' -or [version]$Matches[1] -lt [version]'3.21') {
    throw 'CMake 3.21 or newer must be first on PATH.'
}
if (!(Test-Path "$PSScriptRoot\ext\gtest\googletest\src\gtest-all.cc")) {
    throw 'Run git submodule update --init --recursive first.'
}
$revision = git -C $PSScriptRoot rev-parse --short=12 HEAD
if ($LASTEXITCODE) { throw 'Cannot identify the current Git revision.' }
New-Item -ItemType Directory -Force -Path $out | Out-Null
if (!$OpenSSLRoot) {
    $OpenSSLRoot = Join-Path $out "ssl-$version"
    if (!(Test-Path "$OpenSSLRoot\built.txt")) {
        Build-StaticOpenSSL
        Set-Content -Path "$OpenSSLRoot\built.txt" -Value $version
    }
}
$OpenSSLRoot = (Resolve-Path -LiteralPath $OpenSSLRoot).Path
foreach ($file in 'lib\libssl.lib', 'lib\libcrypto.lib', 'include\openssl\ssl.h') {
    if (!(Test-Path -LiteralPath (Join-Path $OpenSSLRoot $file))) { throw "Missing $OpenSSLRoot\$file" }
}

# Some Windows CMake distributions omit the Ninja resource dependency helper.
$cmakeBin = Split-Path (Get-Command cmake.exe).Source
$rcDeps = if (Test-Path "$cmakeBin\cmcldeps.exe") { 'ON' } else { 'OFF' }
Invoke-BuildTool cmake.exe @('-S', $PSScriptRoot, '-B', $build, '-G', 'Ninja',
    "-DCMAKE_NINJA_CMCLDEPS_RC=$rcDeps",
    '-DCMAKE_C_COMPILER=cl.exe', '-DCMAKE_CXX_COMPILER=cl.exe',
    '-DCMAKE_BUILD_TYPE=Release', '-DINPUTLEAP_BUILD_GUI=OFF', '-DINPUTLEAP_BUILD_TESTS=ON',
    "-DINPUTLEAP_VERSION_DESC=git-$revision", "-DOPENSSL_ROOT_DIR=$OpenSSLRoot",
    "-DOPENSSL_INCLUDE_DIR:PATH=$OpenSSLRoot\include", "-DSSL_EAY_RELEASE:FILEPATH=$OpenSSLRoot\lib\libssl.lib",
    "-DLIB_EAY_RELEASE:FILEPATH=$OpenSSLRoot\lib\libcrypto.lib")
Invoke-BuildTool cmake.exe @('--build', $build, '--parallel', "$Jobs")
foreach ($name in 'input-leapc.exe', 'input-leaps.exe') {
    $identity = & "$build\bin\$name" --version 2>&1
    if ($LASTEXITCODE -ne 0 -or "$identity" -notmatch "git-$revision") {
        throw "Unexpected version from $name ($identity)"
    }
}
Invoke-BuildTool ctest.exe @('--test-dir', $build, '--output-on-failure', '--no-tests=error', '-R', '^unittests$')
if ($RunLoopbackTests) {
    Push-Location "$build\bin"
    try {
        & .\integtests.exe '--gtest_filter=IpcTests.*:NetworkTests.*' > ..\loopback.log
        if ($LASTEXITCODE) { throw "Loopback tests failed. See $build\loopback.log" }
        Get-Content ..\loopback.log -Tail 3
    } finally {
        Pop-Location
    }
}
Write-Host "Tested $revision. Binaries are in $build\bin"
