<#
  sync-keil.ps1 - add new .c files under Core/Src into the Keil project
  Usage: powershell -ExecutionPolicy Bypass -File tools\sync-keil.ps1
#>
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$proj = Join-Path $root 'MDK-ARM\MasterCar.uvprojx'

if (-not (Test-Path $proj)) { Write-Error "project not found: $proj" }

$xml = Get-Content $proj -Raw -Encoding UTF8

$listed = [regex]::Matches($xml, '<FilePath>(.*?)</FilePath>') |
          ForEach-Object { $_.Groups[1].Value } |
          ForEach-Object { $_.ToLower() }

$actual = Get-ChildItem (Join-Path $root 'Core\Src') -Filter *.c |
          ForEach-Object { '..\Core\Src\' + $_.Name }

$missing = $actual | Where-Object { $listed -notcontains $_.ToLower() }

if (-not $missing) {
    Write-Host 'No new files. Project is up to date.' -ForegroundColor Green
    exit 0
}

Write-Host ('Found ' + $missing.Count + ' new file(s):') -ForegroundColor Yellow
$missing | ForEach-Object { Write-Host ('  + ' + $_) }

$insert = ($missing | ForEach-Object {
    '<File><FileName>' + (Split-Path $_ -Leaf) + '</FileName><FileType>1</FileType><FilePath>' + $_ + '</FilePath></File>'
}) -join ''

$xml = $xml -replace '(<GroupName>App</GroupName><Files>)', ('$1' + $insert)

Copy-Item $proj ($proj + '.bak') -Force
[System.IO.File]::WriteAllText($proj, $xml, (New-Object System.Text.UTF8Encoding($false)))

Write-Host 'Done. Backup saved as .uvprojx.bak. Reopen the project in Keil.' -ForegroundColor Green
