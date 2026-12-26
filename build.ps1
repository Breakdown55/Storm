param([switch]$EngineOnly, [switch]$BoardOnly)
$ErrorActionPreference = 'Stop'
if ($EngineOnly -and $BoardOnly) { throw 'Select one build target or omit both switches.' }
Push-Location -LiteralPath $PSScriptRoot
try {
    if (!$EngineOnly) {
        $compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
        & $compiler /nologo /optimize+ /codepage:65001 /target:winexe /out:PlayStorm.exe /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Web.Extensions.dll src\Board.cs
        if ($LASTEXITCODE) { throw 'Board build failed' }
    }
    if (!$BoardOnly) {
        $null = New-Item -ItemType Directory -Path 'build' -Force
        $flags = @('-std=c++17','-O3','-pthread','-march=x86-64-v3','-DNDEBUG')
        $engine = @('-DSTORM','-DMAP_TABLES','-Isrc/scan','-flto=1')
        $driver = @('-Isrc/egdb-intl','-include','cstdint','-include','cstring','-include','algorithm')
        $sources = @(Get-ChildItem -File -Recurse -LiteralPath src -Filter '*.cpp' | Sort-Object FullName)
        $headers = Get-ChildItem -File -Recurse -LiteralPath src | Where-Object { $_.Extension -in '.hpp','.h','.txt' }
        $stamp = @($headers + (Get-Item -LiteralPath 'build.ps1') | Sort-Object LastWriteTimeUtc -Descending)[0].LastWriteTimeUtc
        $objects = foreach ($source in $sources) {
            $object = Join-Path 'build' ($source.Directory.Name + '-' + $source.BaseName + '.o')
            $opts = if ($source.FullName.Contains('egdb-intl')) { $driver } else { $engine }
            if (!(Test-Path -LiteralPath $object) -or
                (Get-Item -LiteralPath $object).LastWriteTimeUtc -lt $source.LastWriteTimeUtc -or
                (Get-Item -LiteralPath $object).LastWriteTimeUtc -lt $stamp) {
                Write-Host "Compiling $($source.Name)"
                & g++ @flags @opts -c $source.FullName -o $object
                if ($LASTEXITCODE) { throw "Build failed at $($source.Name)" }
            }
            $object
        }
        & g++ @flags -flto=1 -static '-Wl,--stack,16777216' -s @objects -o Storm.exe
        if ($LASTEXITCODE) { throw 'Could not link Storm.exe' }
    }
}
finally { Pop-Location }
