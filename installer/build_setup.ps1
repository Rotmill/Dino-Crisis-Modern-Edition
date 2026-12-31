# Сборка DinoCrisisME_Setup.exe.
#
# Всё содержимое мода складывается в payload.zip и вшивается в exe ресурсом:
# у пользователя один файл, распаковывать нечего. Компилятор берётся из состава
# .NET Framework — он есть в любой Windows, ставить ничего не нужно.
#
#     powershell -ExecutionPolicy Bypass -File build_setup.ps1
#
# Результат: <пакет>\Game\DinoCrisisME_Setup.exe (рядом README.txt).

# -Out <файл> (10.10.2026) - собрать установщик в другое место (проверка, пока Game\DinoCrisisME_Setup.exe открыт)
param([string] $Out = '')

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$Root    = Split-Path -Parent $PSScriptRoot        # _source
$Package = Split-Path -Parent $Root                # папка пакета
# 06.10.2026 (игрок: «установщик игры и инструмент для моддинга идут раздельно»): публикуемое для игры - в Game\
# (установщик и README.txt), для приложения модов - в Studio\ (rebuild.ps1, шаг 10)
$GameOut = Join-Path $Package 'Game'
New-Item -ItemType Directory -Path $GameOut -Force | Out-Null
if (-not $Out) { $Out = Join-Path $GameOut 'DinoCrisisME_Setup.exe' }

# 28.12.2026: the patch of a version (mod\versions\<id>\runtime.dcpatch, step 8b of rebuild.ps1) is of our files as they were
# then. A file of mod\src changed after that would stop setup on that disc only - said here, for every version at once
$sha = [Security.Cryptography.SHA256]::Create(); $have = @{}; $stale = @()
foreach ($vp in Get-ChildItem (Join-Path $Root 'mod\versions') -Filter 'runtime.dcpatch' -Recurse) {
    foreach ($l in [IO.File]::ReadLines($vp.FullName)) {
        if (-not $l.StartsWith('F runtime/')) { continue }
        $q = $l.Split(' '); $kind, $name = $q[1].Split('/')[1..2]
        $f = Join-Path $Root ('mod\src\' + $(if ($kind -eq 'src') { 'runtime' } else { $kind }) + '\' + $name)
        if (-not (Test-Path -LiteralPath $f)) { continue }        # a file of the framework: its own patch checks it
        if (-not $have.ContainsKey($f)) { $have[$f] = [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($f))).Replace('-', '').ToLowerInvariant() }
        if ($have[$f] -ne $q[2]) { $stale += ((Split-Path $vp.DirectoryName -Leaf) + ': ' + $name) }
    }
}
if ($stale.Count) { throw ('the patches of the versions are of other files than mod\src now (rebuild.ps1, step 8b again): ' + ($stale -join ', ')) }

$stage = Join-Path $env:TEMP ('dcme_stage_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$zip   = Join-Path $env:TEMP ('dcme_payload_' + [Guid]::NewGuid().ToString('N').Substring(0, 8) + '.zip')

try {
    # ── содержимое ──────────────────────────────────────────────────────────
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    Copy-Item (Join-Path $Root 'mod') $stage -Recurse -Force
    New-Item -ItemType Directory -Path (Join-Path $stage 'installer') -Force | Out-Null
    # 27.10.2026: Setup.cs запускает dcme_install.py на Python мода (mod\tools\python); dcme-install.ps1 остаётся
    # только в _source, для сверки
    Copy-Item (Join-Path $PSScriptRoot 'dcme_install.py') (Join-Path $stage 'installer') -Force
    # 13.12.2026 (Linux, from PR 27 by ariusxi): the native Linux setup (it reuses dcme_install.py), its terminal output,
    # the icon of its menu entry, and linux\ (the Wine launcher dcme-wine and the README) - the same payload serves both
    foreach ($f in 'dcme_install_linux.py', 'dcme_cli.py', 'dc_icon_source_512.png') {
        Copy-Item (Join-Path $PSScriptRoot $f) (Join-Path $stage 'installer') -Force
    }
    Copy-Item (Join-Path $Root 'linux') $stage -Recurse -Force
    Copy-Item (Join-Path $GameOut 'README.txt') $stage -Force

    # Кэш Python в поставку не идёт.
    #
    # ⛔ Никаких масок вроде «*.obj» здесь быть не должно: камерная коллизия —
    # это 121 файл .obj, и такая «чистка» вырезала её из установщика целиком.
    # Папка mod — не дерево сборки, объектников и pdb в ней не бывает.
    Get-ChildItem $stage -Recurse -Include '__pycache__','*.pyc' -Force |
        Remove-Item -Recurse -Force -ErrorAction SilentlyContinue

    # 29.12.2026: Uninstall.exe (11.10.2026) is no longer in the package. 11 of 64 engines of VirusTotal took that of 1.08 for
    # malware, and the package with it: it copied itself to %TEMP% and deleted the copy through a hidden cmd, as malware does.
    # The game writes nothing outside its folder: it is removed by deleting the folder and the desktop shortcut (README.txt)

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip)
    # 28.12.2026: .NET Framework writes backslashes into the names of the zip; the same payload is DinoCrisisME_unpacked.zip for
    # Linux, where unpackers may take them for a part of the name - the names get forward slashes (Setup.cs reads both)
    & (Join-Path $Root 'mod\tools\python\python.exe') -I (Join-Path $Root 'tools\zip_slashes.py') $zip
    if ($LASTEXITCODE -ne 0) { throw "zip_slashes.py $LASTEXITCODE" }
    $mb = (Get-Item $zip).Length / 1MB
    Write-Host ("payload.zip: {0:N1} MB" -f $mb)

    # ── компиляция ──────────────────────────────────────────────────────────
    $csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    if (-not (Test-Path $csc)) { throw "csc.exe не найден: $csc" }

    # Значок — тот же, что у самой игры: один файл на мод и установщик.
    $icon = Join-Path $Root 'mod\project\dc_icon.ico'
    if (-not (Test-Path $icon)) { throw "нет значка: $icon" }

    # 29.12.2026: what the file is (Properties > Details, Task Manager): the fields were empty and the version 0.0.0.0. The version
    # is that of the main menu (dc_version.h). A file of its own, not Setup.cs: the universal setup is built of that one too
    $vm = [regex]::Match([IO.File]::ReadAllText((Join-Path $Root 'mod\src\runtime\dc_version.h')), 'DCME_VERSION "[^"]*v(\d+)\.(\d+)"')
    if (-not $vm.Success) { throw 'no version in mod\src\runtime\dc_version.h' }
    $num = '{0}.{1}.0.0' -f [int]$vm.Groups[1].Value, [int]$vm.Groups[2].Value
    $info = Join-Path $stage 'SetupInfo.cs'
    [IO.File]::WriteAllLines($info, @(
        'using System.Reflection;',
        '[assembly: AssemblyTitle("Dino Crisis Modern Edition Setup")]',
        '[assembly: AssemblyProduct("Dino Crisis Modern Edition")]',
        '[assembly: AssemblyDescription("Fan mod, not made or endorsed by Capcom")]',
        '[assembly: AssemblyCompany("ROTMILL")]',
        '[assembly: AssemblyCopyright("Copyright (c) 2026 ROTMILL")]',
        ('[assembly: AssemblyVersion("' + $num + '")]'),
        ('[assembly: AssemblyInformationalVersion("' + $vm.Groups[1].Value + '.' + $vm.Groups[2].Value + '")]')))

    $args = @(
        '/target:winexe', '/platform:x64', '/optimize+', '/nologo',
        '/r:System.Windows.Forms.dll', '/r:System.Drawing.dll',
        '/r:System.IO.Compression.dll', '/r:System.IO.Compression.FileSystem.dll',
        "/win32icon:$icon",
        "/resource:$(Join-Path $PSScriptRoot 'bg.jpg'),bg.jpg",
        "/resource:$zip,payload.zip",
        "/out:$Out",
        (Join-Path $PSScriptRoot 'Setup.cs'), $info
    )
    & $csc @args
    if ($LASTEXITCODE -ne 0) { throw "csc завершился с кодом $LASTEXITCODE" }

    Write-Host ("{0}: {1:N0} байт" -f (Split-Path $Out -Leaf), (Get-Item $Out).Length)
}
finally {
    Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $zip -Force -ErrorAction SilentlyContinue
}
