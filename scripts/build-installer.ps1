#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$Zip,
    [string]$MakeNSIS = 'makensis.exe'
)
$ErrorActionPreference = 'Stop'
$zipPath = (Resolve-Path -LiteralPath $Zip).Path
$hash = (Get-Content -LiteralPath "$zipPath.sha256" -Raw).Split(' ')[0]
if ((Get-FileHash -LiteralPath $zipPath).Hash -ne $hash) { throw '便携包校验失败' }
$dir = Split-Path -Parent $zipPath
$work = Join-Path $dir ('installer-' + [guid]::NewGuid().ToString('N'))
$files = Join-Path $work 'app'
[IO.Compression.ZipFile]::ExtractToDirectory($zipPath, $files)
$version = (Get-Item -LiteralPath (Join-Path $files 'JianYiOrbitPaste.exe')).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw '版本号无效' }
$output = Join-Path $dir "JianYiOrbitPaste-$version-windows-x64-setup.exe"
# 仅卸载便携包中列出的文件，保留用户后来添加的文件。
$manifest = Join-Path $work 'uninstall.nsh'
$commands = foreach ($item in (Get-ChildItem -LiteralPath $files -Recurse -Force | Sort-Object FullName -Descending)) {
    $relative = [IO.Path]::GetRelativePath($files, $item.FullName).Replace('$', '$$')
    $action = if ($item.PSIsContainer) { 'RMDir' } else { 'Delete' }
    $action + ' "$INSTDIR\' + $relative + '"'
}
[IO.File]::WriteAllText($manifest, ($commands -join "`n") + "`n")
& $MakeNSIS /V2 /INPUTCHARSET UTF8 "/DVERSION=$version" "/DFILES=$files" "/DMANIFEST=$manifest" "/DOUTPUT=$output" "$PSScriptRoot\install-windows.nsi"
if ($LASTEXITCODE) { throw '安装包编译失败' }
$sum = (Get-FileHash -LiteralPath $output).Hash.ToLowerInvariant()
[IO.File]::WriteAllText("$output.sha256", "$sum  $([IO.Path]::GetFileName($output))`n")
Get-Item -LiteralPath $output
