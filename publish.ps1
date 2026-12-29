#Requires -Version 5.1
<#
.SYNOPSIS
    把构建产物复制为最终发布文件名。
#>
param(
    [Parameter(Mandatory = $true)][string]$SourceExe,
    [Parameter(Mandatory = $true)][string]$OutputExe
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$src = [System.IO.Path]::GetFullPath($SourceExe)
$dst = [System.IO.Path]::GetFullPath($OutputExe)

if (-not (Test-Path -LiteralPath $src -PathType Leaf)) {
    throw "未找到构建产物: $src"
}
$dstParent = Split-Path -Path $dst -Parent
if ($dstParent -and -not (Test-Path -LiteralPath $dstParent)) {
    New-Item -ItemType Directory -Path $dstParent -Force | Out-Null
}
if (-not [string]::Equals($src, $dst, [System.StringComparison]::OrdinalIgnoreCase)) {
    Copy-Item -LiteralPath $src -Destination $dst -Force
}
Write-Host "已发布: $dst"
