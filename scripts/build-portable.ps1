#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt\6.5.3\msvc2019_64',
    [int]$Parallel = 10,
    [ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9-]*$')]
    [string]$BuildName = 'release'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$qt = (Resolve-Path -LiteralPath $QtRoot).Path
$cache = [IO.Directory]::CreateDirectory((Join-Path $root '.tmp')).FullName
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $where = Join-Path $env:ProgramFiles 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $where)) {
        $where = Join-Path $([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    }
    $vs = & $where -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw '请先安装 Visual Studio C++ 生成工具。' }
    & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}
Get-Command cmake, ctest, ninja, cl.exe | Out-Null
$packages = @{
    'QXlsx' = 'https://codeload.github.com/QtExcel/QXlsx/tar.gz/refs/tags/v1.4.8'
    'yaml-cpp' = 'https://codeload.github.com/jbeder/yaml-cpp/tar.gz/refs/tags/0.8.0'
}
foreach ($name in $packages.Keys) {
    $file = Join-Path $cache "$name.tar.gz"
    if (-not (Test-Path -LiteralPath $file)) {
        Invoke-WebRequest -Uri $packages[$name] -OutFile $file -TimeoutSec 90
    }
}
# CMake 用工程中固定的 SHA-256 校验依赖包。
Push-Location -LiteralPath $root
try {
    $build = Join-Path $root "build\$BuildName"
    cmake --preset release -B $build "-DCMAKE_PREFIX_PATH=$qt"
    if ($LASTEXITCODE) { throw 'CMake 配置失败。' }
    cmake --build $build --parallel $Parallel
    if ($LASTEXITCODE) { throw '编译失败。' }
    $summary = Join-Path $build 'test-summary.xml'
    ctest --test-dir $build --output-on-failure --output-junit $summary
    if ($LASTEXITCODE) { throw '测试未通过。' }
    $report = [xml](Get-Content -LiteralPath $summary -Raw -Encoding utf8)
    foreach ($test in $report.SelectNodes('//testcase[skipped]')) {
        Write-Warning "跳过测试 $($test.name)，该项未验证。"
    }

    $version = (Select-String -LiteralPath (Join-Path $build 'CMakeCache.txt') -Pattern '^CMAKE_PROJECT_VERSION:STATIC=(.+)$').Matches.Groups[1].Value
    if ($version -notmatch '^\d+\.\d+\.\d+$') { throw '没有找到版本号。' }
    $id = [guid]::NewGuid().ToString('N')
    $package = [IO.Directory]::CreateDirectory((Join-Path $cache "portable-$id")).FullName
    $exe = Join-Path $package 'JianYiOrbitPaste.exe'
    Copy-Item -LiteralPath (Join-Path $build 'bin\JianYiOrbitPaste.exe') -Destination $exe
    & (Join-Path $qt 'bin\windeployqt.exe') --release --no-compiler-runtime --no-translations --no-system-d3d-compiler --no-opengl-sw $exe
    if ($LASTEXITCODE) { throw '部署 Qt 运行库失败。' }
    foreach ($component in 'Qt6Sql.dll', 'sqldrivers\qsqlite.dll') {
        if (-not (Test-Path -LiteralPath (Join-Path $package $component) -PathType Leaf)) {
            throw "便携包缺少 SQLite 组件 $component"
        }
    }
    # 仅随包分发本地 SQLite 驱动。
    foreach ($driver in 'qsqlodbc.dll', 'qsqlpsql.dll') {
        $path = Join-Path $package "sqldrivers\$driver"
        if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path }
    }
    $runtime = Join-Path $env:VCToolsRedistDir 'x64\Microsoft.VC143.CRT'
    foreach ($dll in Get-ChildItem -LiteralPath $runtime -Filter '*.dll') {
        Copy-Item -LiteralPath $dll.FullName -Destination $package
    }
    $licenses = [IO.Directory]::CreateDirectory((Join-Path $package 'licenses')).FullName
    Copy-Item -LiteralPath 'LICENSE' -Destination $licenses
    Copy-Item -LiteralPath 'resources\pinyin-pro.LICENSE' -Destination $licenses
    Copy-Item -LiteralPath 'resources\LGPL-3.0-only.txt','resources\GPL-3.0-only.txt' -Destination $licenses
    foreach ($name in 'qxlsx', 'yaml-cpp') {
        Copy-Item -LiteralPath (Join-Path $build "_deps\$name-src\LICENSE") -Destination (Join-Path $licenses "$name.LICENSE")
    }
    Copy-Item -LiteralPath 'README.md','README.en.md','NOTICE.md','LICENSE' -Destination $package
    Copy-Item -LiteralPath 'docs' -Recurse -Destination $package
    $outputDir = if ($BuildName -eq 'release') { Join-Path $root 'build' } else { $build }
    $zip = Join-Path $outputDir "JianYiOrbitPaste-$version-windows-x64.zip"
    $candidate = Join-Path $cache "package-$id.zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($package, $candidate)
    $unpack = Join-Path $cache "verify-$id"
    [IO.Compression.ZipFile]::ExtractToDirectory($candidate, $unpack)
    $process = Start-Process -FilePath (Join-Path $unpack 'JianYiOrbitPaste.exe') -WorkingDirectory $unpack -ArgumentList '--smoke-test' -WindowStyle Hidden -PassThru
    if (-not $process.WaitForExit(20000) -or $process.ExitCode -ne 0) { throw '解压启动验证失败。' }
    [IO.File]::Copy($candidate, $zip, $true)
    $checksum = Get-FileHash -LiteralPath $zip -Algorithm SHA256
    $line = $checksum.Hash.ToLowerInvariant() + '  ' + [IO.Path]::GetFileName($zip) + "`n"
    [IO.File]::WriteAllText("$zip.sha256", $line, [Text.UTF8Encoding]::new($false))
    $checksum | Format-List
    foreach ($path in @($package, $unpack, $candidate)) {
        $resolved = (Resolve-Path -LiteralPath $path).Path
        if ((Split-Path -Parent $resolved) -ne $cache -or
            (Split-Path -Leaf $resolved) -notin @("portable-$id", "verify-$id", "package-$id.zip")) {
            throw "打包临时路径异常 $resolved"
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
} finally {
    Pop-Location
}
