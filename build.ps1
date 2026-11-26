# Builds a numbered, versioned fnware binary into builds\.
param(
    [switch]$NoCopy
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
Set-Location -LiteralPath $root

$builds = Join-Path $root 'builds'
New-Item -ItemType Directory -Force -Path $builds | Out-Null

# Every build gets a higher number; old ones are never deleted.
$next = 43
Get-ChildItem -LiteralPath $builds -Filter 'fnware_v*.exe' -ErrorAction SilentlyContinue | ForEach-Object {
    if ($_.BaseName -match 'fnware_v(\d+)') {
        $n = [int]$Matches[1]
        if ($n -ge $next) { $next = $n + 1 }
    }
}
$version = "0.4.$next"
$outName = "fnware_v$('{0:D3}' -f $next).exe"
$outPath = Join-Path $builds $outName
$resPath = Join-Path $builds 'driver.res'

# Keep the compiled version string in sync with the updater.
$versionHeader = Join-Path $root 'include\core\build_version.hpp'
Set-Content -LiteralPath $versionHeader -Encoding UTF8 -Value @(
    '#pragma once'
    "inline constexpr const char* kBuildVersion = `"$version`";"
) -NoNewline:$false

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { $vswhere = "${env:ProgramFiles}\Microsoft Visual Studio\Installer\vswhere.exe" }

$inc = @(
    "/I`"$root\include`"",
    "/I`"$root\include\core`"",
    "/I`"$root\include\sdk`"",
    "/I`"$root\include\render`"",
    "/I`"$root\ext\imgui`""
) -join ' '

$src = @(
    "`"$root\src\main.cpp`"",
    "`"$root\src\cheat.cpp`"",
    "`"$root\src\overlay.cpp`"",
    "`"$root\src\menu.cpp`"",
    "`"$root\src\license.cpp`"",
    "`"$root\src\gate.cpp`"",
    "`"$root\src\updater.cpp`"",
    "`"$root\src\driver_setup.cpp`"",
    "`"$root\ext\imgui\imgui.cpp`"",
    "`"$root\ext\imgui\imgui_draw.cpp`"",
    "`"$root\ext\imgui\imgui_tables.cpp`"",
    "`"$root\ext\imgui\imgui_widgets.cpp`"",
    "`"$root\ext\imgui\imgui_impl_dx11.cpp`"",
    "`"$root\ext\imgui\imgui_impl_win32.cpp`""
) -join ' '

$defs = '/D NOMINMAX /D WIN32_LEAN_AND_MEAN /D _CRT_SECURE_NO_WARNINGS /D IMGUI_DEFINE_MATH_OPERATORS'
$keyFile = Join-Path $root 'deploy.key'
if (Test-Path -LiteralPath $keyFile) {
    $deploySecret = (Get-Content -LiteralPath $keyFile -Raw).Trim()
    if ($deploySecret) { $defs += " /DADVT_DEPLOY_SECRET=`"$deploySecret`"" }
}
$link = "/SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTUAC:NO /MANIFESTINPUT:`"$root\fnware.manifest`" d3d11.lib dxgi.lib d3dcompiler.lib dwmapi.lib gdi32.lib user32.lib shell32.lib ole32.lib dcomp.lib imm32.lib winmm.lib d3d9.lib advapi32.lib wininet.lib psapi.lib"

# Compile the embedded driver (WHQL .sys) into a resource first.
$rcFlags = "/nologo /fo `"$resPath`" `"$root\driver.rc`""
$clFlags = "/std:c++20 /EHsc /O2 /W3 /nologo /utf-8 $defs $inc $src `"$resPath`" /Fe:`"$outPath`" /link $link"

$cl = Get-Command cl.exe -ErrorAction SilentlyContinue
if (-not $cl) {
    if (-not (Test-Path $vswhere)) { throw "cl.exe / vswhere not found" }
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vcvars = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
    Write-Host "[*] Loading MSVC from $vcvars"
    cmd /c "`"$vcvars`" >nul 2>&1 && rc.exe $rcFlags && cl.exe $clFlags"
    if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }
} else {
    & rc.exe /nologo /fo $resPath "$root\driver.rc"
    if ($LASTEXITCODE -ne 0) { throw "Resource compile failed ($LASTEXITCODE)" }
    & cl.exe /std:c++20 /EHsc /O2 /W3 /nologo /utf-8 $defs.Split(' ') $inc.Split(' ') $src.Split(' ') $resPath /Fe:"$outPath" /link $link.Split(' ')
    if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }
}

if (-not $NoCopy) {
    $rootExe = Join-Path $root 'fnware.exe'
    try {
        Copy-Item -LiteralPath $outPath -Destination $rootExe -Force -ErrorAction Stop
        Write-Host "[+] Updated $rootExe"
    } catch {
        Write-Host "[!] Could not replace $rootExe (old instance running?). Use $outName from builds\."
    }
}

Write-Host "[+] Built $outPath  (version $version)"
