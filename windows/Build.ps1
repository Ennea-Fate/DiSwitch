param(
    [string] $QtRoot = $env:QTDIR,
    [string] $MinGWRoot,
    [string] $OutputDirectory = (Join-Path $PSScriptRoot 'dist'),
    [switch] $Test
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not $QtRoot -or -not (Test-Path -LiteralPath (Join-Path $QtRoot 'include\QtWidgets\QApplication'))) {
    throw 'Set -QtRoot to a Qt 6.8+ Windows x64 SDK, e.g. C:\Qt\6.12.1\mingw_64.'
}
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).ProviderPath
$deploy = Join-Path $QtRoot 'bin\windeployqt.exe'
if (-not (Test-Path -LiteralPath $deploy)) {
    throw 'windeployqt.exe is missing from this Qt SDK.'
}

$mingw = Test-Path -LiteralPath (Join-Path $QtRoot 'lib\libQt6Widgets.a')
if ($mingw) {
    if (-not $MinGWRoot) {
        $toolsDir = Join-Path (Split-Path (Split-Path $QtRoot)) 'Tools'
        $installations = @(Get-ChildItem -LiteralPath $toolsDir -Directory -Filter 'mingw*_64' -ErrorAction SilentlyContinue |
            Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'bin\g++.exe') })
        if ($installations.Count -ne 1) {
            throw 'Set -MinGWRoot to the MinGW compiler for this Qt SDK, e.g. C:\Qt\Tools\mingw1510_64.'
        }
        $MinGWRoot = $installations[0].FullName
    }
    $mingwBin = Join-Path (Resolve-Path -LiteralPath $MinGWRoot).ProviderPath 'bin'
    foreach ($tool in 'g++.exe', 'windres.exe', 'dlltool.exe') {
        if (-not (Test-Path -LiteralPath (Join-Path $mingwBin $tool))) { throw "$tool is missing from $mingwBin." }
    }
} elseif (-not (Test-Path -LiteralPath (Join-Path $QtRoot 'lib\Qt6Widgets.lib'))) {
    throw 'The Qt SDK does not contain a Qt Widgets import library for MinGW or MSVC.'
}

$rust = Get-Command rustc.exe -CommandType Application -ErrorAction SilentlyContinue
if (-not $rust) {
    $rust = Get-Command (Join-Path $env:USERPROFILE '.cargo\bin\rustc.exe') -CommandType Application -ErrorAction SilentlyContinue
}
if (-not $rust) {
    throw 'Install the stable x86_64-pc-windows-msvc Rust toolchain from https://rustup.rs/.'
}

if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw 'Visual Studio Build Tools with the Desktop development with C++ workload are required.'
    }
    $vsRoot = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsRoot) {
        throw 'No Visual Studio installation with the MSVC C++ x64 compiler was found.'
    }
    $vsDev = Join-Path $vsRoot 'Common7\Tools\VsDevCmd.bat'
    $envLines = & $env:ComSpec /d /c ('"{0}" -no_logo -arch=amd64 -host_arch=amd64 && set' -f $vsDev)
    if ($LASTEXITCODE -ne 0) { throw 'VsDevCmd failed.' }
    foreach ($entry in $envLines) {
        if ($entry -match '^(Path|INCLUDE|LIB|LIBPATH|VCToolsInstallDir|WindowsSdkDir|VSCMD_ARG_TGT_ARCH|VCINSTALLDIR|VCIDEInstallDir|VCToolsRedistDir)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
}

$rustExe = $rust.Source
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$intermediate = Join-Path $OutputDirectory 'build'
$portable = Join-Path $OutputDirectory 'DiSwitch'
New-Item -ItemType Directory -Force -Path $intermediate, $portable | Out-Null
$monitorDll = Join-Path $portable 'DiSwitchMonitor.dll'
$importLib = Join-Path $intermediate 'DiSwitchMonitor.lib'
$executable = Join-Path $portable 'DiSwitch.exe'

$originalPath = $env:Path
Push-Location -LiteralPath $PSScriptRoot
try {
    if ($Test) {
        $testExe = Join-Path $intermediate 'monitor-tests.exe'
        & $rustExe --edition 2021 --target x86_64-pc-windows-msvc --test monitor.rs -o $testExe
        if ($LASTEXITCODE -ne 0) { throw 'Rust test build failed.' }
        & $testExe
        if ($LASTEXITCODE -ne 0) { throw 'Rust tests failed.' }
    }

    $rustArgs = @(
        '--edition', '2021', '--target', 'x86_64-pc-windows-msvc', '--crate-type', 'cdylib',
        '-C', 'opt-level=s', '-C', 'lto=thin', '-C', 'panic=abort', '-C', 'target-feature=+crt-static',
        '-C', "link-arg=/IMPLIB:$importLib", 'monitor.rs', '-o', $monitorDll
    )
    & $rustExe @rustArgs
    if ($LASTEXITCODE -ne 0) { throw 'Rust DLL build failed.' }

    $includeDirs = @('include', 'include\QtCore', 'include\QtGui', 'include\QtWidgets') |
        ForEach-Object { Join-Path $QtRoot $_ }
    $includeDirs += (Resolve-Path '..\i18n').Path
    $qmFiles = foreach ($ts in Get-ChildItem '..\i18n\diswitch_*.ts') {
        $name = $ts.BaseName + '.qm'
        & "$QtRoot\bin\lrelease.exe" -silent $ts.FullName -qm (Join-Path $intermediate $name) | Out-Host
        if ($LASTEXITCODE) { throw 'Translation compilation failed.' }
        "<file>$name</file>"
    }
    if (!$qmFiles) { throw 'No translation catalogs found.' }
    $qrc = Join-Path $intermediate 'languages.qrc'
    "<RCC><qresource prefix=`"/i18n`">$qmFiles</qresource></RCC>" | Set-Content $qrc -Encoding UTF8
    $translations = Join-Path $intermediate 'languages.cpp'
    & "$QtRoot\bin\rcc.exe" $qrc -o $translations
    if ($LASTEXITCODE) { throw 'Translation embedding failed.' }
    if ($mingw) {
        $env:Path = "$mingwBin;$env:Path"
        $definition = Join-Path $intermediate 'DiSwitchMonitor.def'
        @('LIBRARY DiSwitchMonitor.dll', 'EXPORTS', '    pk_detect', '    pk_switch', '    pk_toggle') |
            Set-Content -LiteralPath $definition -Encoding ASCII
        $gnuImportLib = Join-Path $intermediate 'libDiSwitchMonitor.dll.a'
        & "$mingwBin\dlltool.exe" -m i386:x86-64 -d $definition -l $gnuImportLib
        if ($LASTEXITCODE -ne 0) { throw 'MinGW import library generation failed.' }

        $resource = Join-Path $intermediate 'DiSwitch-resource.o'
        & "$mingwBin\windres.exe" -i DiSwitch.rc -o $resource -O coff
        if ($LASTEXITCODE -ne 0) { throw 'Windows resource compilation failed.' }
        $compileArgs = @(
            '-std=c++17', '-Os', '-s', '-Wall', '-Wextra', '-DNDEBUG', '-DUNICODE', '-D_UNICODE'
            ($includeDirs | ForEach-Object { "-I$_" })
            'main.cpp', $translations, $resource, $gnuImportLib, "-L$QtRoot\lib",
            '-lQt6Widgets', '-lQt6Gui', '-lQt6Core', '-luser32', '-mwindows', '-o', $executable
        )
        & "$mingwBin\g++.exe" @compileArgs
    } else {
        $cl = (Get-Command cl.exe -CommandType Application).Source
        $rc = (Get-Command rc.exe -CommandType Application).Source
        $resource = Join-Path $intermediate 'DiSwitch.res'
        & $rc /nologo "/fo$resource" DiSwitch.rc
        if ($LASTEXITCODE -ne 0) { throw 'Windows resource compilation failed.' }
        $compileArgs = @(
            '/nologo', '/std:c++17', '/Zc:__cplusplus', '/permissive-', '/utf-8', '/EHsc', '/O1', '/MD', '/W4',
            '/DNDEBUG', '/DUNICODE', '/D_UNICODE'
            ($includeDirs | ForEach-Object { "/I$_" })
            "/Fo$intermediate/", 'main.cpp', $translations, $importLib, $resource
            '/link', '/SUBSYSTEM:WINDOWS', '/ENTRY:mainCRTStartup', '/MANIFEST:NO', '/OPT:REF', '/OPT:ICF',
            "/OUT:$executable", "/LIBPATH:$QtRoot\lib", 'Qt6Widgets.lib', 'Qt6Gui.lib', 'Qt6Core.lib', 'User32.lib'
        )
        & $cl @compileArgs
    }
    if ($LASTEXITCODE -ne 0) { throw 'Qt application compilation or linking failed.' }

    $env:Path = "$(Join-Path $QtRoot 'bin');$env:Path"
    $deployHelp = (& $deploy --help) -join [Environment]::NewLine
    $deployArgs = @('--release', '--no-translations', '--no-opengl-sw', '--no-system-d3d-compiler')
    if ($deployHelp.Contains('--no-system-dxc-compiler')) {
        $deployArgs += '--no-system-dxc-compiler'
    }
    if ($deployHelp.Contains('--skip-plugin-types')) {
        $deployArgs += @('--skip-plugin-types', 'generic,iconengines,imageformats,networkinformation,styles,tls')
    }
    & $deploy @deployArgs $executable
    if ($LASTEXITCODE -ne 0) { throw 'Qt runtime deployment failed.' }
    if (-not (Test-Path -LiteralPath (Join-Path $portable 'platforms\qwindows.dll'))) {
        throw 'The Qt Windows platform plugin was not deployed.'
    }
    foreach ($name in 'DiSwitchMonitor.dll.lib', 'DiSwitchMonitor.dll.exp', 'DiSwitchMonitor.pdb') {
        $artifact = Join-Path $portable $name
        if (Test-Path -LiteralPath $artifact) {
            Move-Item -LiteralPath $artifact -Destination (Join-Path $intermediate $name) -Force
        }
    }
    Write-Output $executable
} finally {
    $env:Path = $originalPath
    Pop-Location
}
