#Requires -Version 7.0
$ErrorActionPreference='Stop'
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC not found' }
& "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$bin = Join-Path $PSScriptRoot 'Saved/CoreTest'
New-Item -Path $bin -ItemType Directory -Force | Out-Null
& cl.exe /nologo /EHsc /std:c++20 /W4 /WX /utf-8 "/I$PSScriptRoot\Plugins\HHDEV\Source\HHDEVRuntime\Public" "$PSScriptRoot\Tests\Core.cpp" "/Fo$bin\Core.obj" "/Fe$bin\Core.exe"
if ($LASTEXITCODE) { throw 'Core compile failed' }
& "$bin\Core.exe"
if ($LASTEXITCODE) { throw 'Core checks failed' }
