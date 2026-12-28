param([switch]$EngineOnly, [switch]$BoardOnly, [switch]$PGO)
$ErrorActionPreference = 'Stop'
if ($EngineOnly -and $BoardOnly) { throw 'Select one build target or omit both switches.' }
if ($PGO -and $BoardOnly) { throw 'Profiling requires an engine build.' }

function Invoke-StormWorkload([string]$Executable) {
    # Use the boards alone. Turn off opening replies and endgame tables
    # so the profile records searches, even on a fresh checkout.
    $positions = foreach ($name in 'studies35','initiative37','defence40','centre-studies','position-studies') {
        foreach ($line in Get-Content -LiteralPath "data/$name") {
            $board = $line.Split(' ')[0]
            if ($board -cnotmatch '^[WB][ewb]{50}$') { throw "Bad position in $name" }
            $board
        }
    }
    if (!$positions.Count) { throw 'No profile positions found' }
    $commands = @(
        'hub'
        'set-param name=threads value=1'
        'set-param name=bb-size value=0'
        'set-param name=book value=false'
        'set-param name=tt-size value=20'
        'init'
        foreach ($board in $positions) {
            'new-game'
            "pos pos=$board"
            'level nodes=327680'
            'go analyze'
        }
        # Keep quit out of the input handler until the last search returns.
        'state'
        'quit'
    )
    $output = $commands | & $Executable hub
    $completed = @($output -match '^done move=').Count
    if ($LASTEXITCODE -or $completed -ne $positions.Count -or ($output -match '^error')) {
        throw "Training completed $completed of $($positions.Count) positions"
    }
    Write-Host "Profiled $completed searches."
}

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
        $folder = 'build'
        $phases = @('normal')
        if ($PGO) {
            # Each run needs clean counters. Both passes must use the same
            # object paths, separate from the incremental, unprofiled build.
            $folder = Join-Path 'build' ('profile-' + [guid]::NewGuid().ToString('N'))
            $null = New-Item -ItemType Directory -Path $folder
            $phases = @('generate', 'use')
        }

        foreach ($phase in $phases) {
            $feedback = @()
            $binary = 'Storm.exe'
            if ($phase -eq 'generate') {
                $feedback = @('-fprofile-generate','-fprofile-update=atomic')
                $binary = Join-Path $folder 'train.exe'
            } elseif ($phase -eq 'use') {
                $feedback = @('-fprofile-use','-fprofile-correction','-fprofile-partial-training',
                              '-Werror=missing-profile')
            }
            $objects = foreach ($source in $sources) {
                # The portable workload never opens the external database.
                $isDriver = $source.FullName.Contains('egdb-intl')
                $directory = if ($isDriver) { 'build' } else { $folder }
                $opts = if ($isDriver) { $driver } else { $engine + $feedback }
                $object = Join-Path $directory ($source.Directory.Name + '-' + $source.BaseName + '.o')
                if (($PGO -and !$isDriver) -or !(Test-Path -LiteralPath $object) -or
                    (Get-Item -LiteralPath $object).LastWriteTimeUtc -lt $source.LastWriteTimeUtc -or
                    (Get-Item -LiteralPath $object).LastWriteTimeUtc -lt $stamp) {
                    Write-Host "Compiling $($source.Name)"
                    & g++ @flags @opts -c $source.FullName -o $object
                    if ($LASTEXITCODE) { throw "Build failed at $($source.Name)" }
                }
                $object
            }
            & g++ @flags -flto=1 @feedback -static '-Wl,--stack,16777216' -s @objects -o $binary
            if ($LASTEXITCODE) { throw "Could not link $binary" }
            if ($phase -eq 'generate') {
                Invoke-StormWorkload $binary
                if (!(Get-ChildItem -LiteralPath $folder -Filter '*.gcda')) {
                    throw 'Compiler did not save profile data'
                }
            }
        }
    }
}
finally { Pop-Location }
