# SPDX-License-Identifier: BUSL-1.1
# docs/OgbCrates-rationale.md

[CmdletBinding()]
param(
    [switch]$Check,
    [string]$Header = '',
    [string]$Bindgen = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$BindgenVersion = 'bindgen 0.73.2'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$Output = Join-Path $RepoRoot 'crates\og-brawler-sys\src\bindings.rs'
if (-not $Header) { $Header = Join-Path $RepoRoot 'include\og_brawler.h' }
if (-not (Test-Path -LiteralPath $Header -PathType Leaf)) { throw "gen_bindings: no header at $Header" }

if (-not $Bindgen) {
    $onPath = Get-Command bindgen -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    $Bindgen = if ($onPath) { $onPath.Source } else { Join-Path $HOME '.cargo\bin\bindgen.exe' }
}
if (-not (Test-Path -LiteralPath $Bindgen -PathType Leaf)) {
    throw "gen_bindings: bindgen not found at $Bindgen; run: cargo install bindgen-cli --version 0.73.2 --locked"
}
$foundVersion = (& $Bindgen --version | Out-String).Trim()
if ($foundVersion -ne $BindgenVersion) { throw "gen_bindings: $Bindgen is '$foundVersion', not '$BindgenVersion'" }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) { throw "gen_bindings: vswhere not found at $vswhere" }
$vsRoot = (& $vswhere -latest -products * -property installationPath | Select-Object -First 1).Trim()
$env:LIBCLANG_PATH = Join-Path $vsRoot 'VC\Tools\Llvm\x64\bin'
if (-not (Test-Path -LiteralPath (Join-Path $env:LIBCLANG_PATH 'libclang.dll') -PathType Leaf)) {
    throw "gen_bindings: no libclang.dll in $env:LIBCLANG_PATH"
}
$clangVersion = (& (Join-Path $env:LIBCLANG_PATH 'clang.exe') --version | Select-Object -First 1).Trim()

$bindgenArgs = @(
    $Header,
    '--rust-target', '1.85.0',
    '--rust-edition', '2024',
    '--use-core',
    '--disable-header-comment',
    '--no-doc-comments',
    '--with-derive-default',
    '--merge-extern-blocks',
    '--sort-semantically',
    '--allowlist-function', 'ogb_.*',
    '--allowlist-type', 'ogb_.*',
    '--allowlist-var', 'OGB_.*',
    '--formatter', 'rustfmt'
)
$clangArgs = @('-x', 'c', '-std=c11', '-ffreestanding', '--target=x86_64-pc-windows-msvc', '-Wno-pragma-once-outside-header')

$scratch = Join-Path ([IO.Path]::GetTempPath()) ("ogb_bindings_{0}.rs" -f [Guid]::NewGuid().ToString('N'))
try {
    & $Bindgen @bindgenArgs -o $scratch -- @clangArgs
    if ($LASTEXITCODE -ne 0) { throw "gen_bindings: bindgen exited $LASTEXITCODE" }
    $body = [IO.File]::ReadAllText($scratch).Replace("`r`n", "`n")
}
finally {
    Remove-Item -LiteralPath $scratch -ErrorAction SilentlyContinue
}

$text = "// SPDX-License-Identifier: BUSL-1.1`n// docs/OgbCrates-rationale.md`n`n" + $body
$bytes = [Text.UTF8Encoding]::new($false).GetBytes($text)
Write-Host "gen_bindings: $foundVersion, libclang $clangVersion, header $Header"

if ($Check) {
    if (-not (Test-Path -LiteralPath $Output -PathType Leaf)) { Write-Host "gen_bindings -Check: $Output is missing"; exit 1 }
    $kept = [IO.File]::ReadAllBytes($Output)
    if ([Linq.Enumerable]::SequenceEqual([byte[]]$kept, [byte[]]$bytes)) {
        Write-Host "gen_bindings -Check: EQUAL, $Output matches the header ($($bytes.Length) bytes)"
        exit 0
    }
    $keptLines = [Text.Encoding]::UTF8.GetString($kept).Split("`n")
    $newLines = $text.Split("`n")
    $limit = [Math]::Min($keptLines.Length, $newLines.Length)
    $first = 0
    while ($first -lt $limit -and $keptLines[$first] -ceq $newLines[$first]) { $first++ }
    Write-Host "gen_bindings -Check: DIFFERENT, $Output does not match the header (kept $($kept.Length) bytes, generated $($bytes.Length))"
    Write-Host ("  first difference at line {0}:" -f ($first + 1))
    Write-Host ("  kept:      {0}" -f $(if ($first -lt $keptLines.Length) { $keptLines[$first] } else { '<end of file>' }))
    Write-Host ("  generated: {0}" -f $(if ($first -lt $newLines.Length) { $newLines[$first] } else { '<end of file>' }))
    exit 1
}

[IO.File]::WriteAllBytes($Output, $bytes)
Write-Host "gen_bindings: wrote $Output ($($bytes.Length) bytes)"
