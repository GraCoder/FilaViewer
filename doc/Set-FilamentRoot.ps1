param(
    [string]$Root = $env:FILAMENT_ROOT
)

$ErrorActionPreference = 'Stop'
if (-not $Root) { $Root = Join-Path $PSScriptRoot '..\..\filament' }
$target = (Get-Item -LiteralPath $Root).FullName
if (-not (Test-Path -LiteralPath (Join-Path $target 'filament\src\details\Renderer.cpp') -PathType Leaf)) {
    throw "Not a Filament source root: $target"
}
$link = Join-Path $PSScriptRoot 'filament-src'
$existing = Get-Item -LiteralPath $link -Force -ErrorAction SilentlyContinue
if ($existing) {
    if ($existing.LinkType -ne 'Junction') { throw "Not a junction, refusing to replace: $link" }
    # Remove only the junction, never recurse into the source tree.
    [System.IO.Directory]::Delete($link, $false)
}
New-Item -ItemType Junction -Path $link -Target $target | Out-Null
Write-Host "$link -> $target"
