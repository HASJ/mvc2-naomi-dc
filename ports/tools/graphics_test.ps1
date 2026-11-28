<#
.SYNOPSIS
  Headless graphics comparison capture and benchmark suite for MvC2 (aspect, 3D resolution/aniso,
  and Bilinear / Cubic / xBR / NNEDI3 / ArtCNN texture filters).
#>
param(
    [string]$OutDir = '',
    [string[]]$Configs = @(),
    [string]$Driver = '',
    [int]$TimeoutSec = 240
)

$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Dist = Join-Path $Root 'ports\build-dist'
$SheetTool = Join-Path $Root 'tools\c\build\make_filter_sheet.exe'
if (-not (Test-Path -LiteralPath $SheetTool -PathType Leaf)) {
    throw 'make_filter_sheet.exe is missing. Build it with cmake --build tools/c/build --target make_filter_sheet.'
}
if ($OutDir -eq '') {
    $OutDir = Join-Path $Root 'ports\build\graphics_test_out'
}
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

$MenuDc = '300:start,500:start,700:start,900:start,1000:b1,1100:right,1200:b1,1300:right,1400:b1,1600:b1,1700:start,1800:p2:start,2000:p2:b1,2100:p2:right,2200:p2:b1,2300:p2:right,2400:p2:b1,2600:p2:b1,2700:p2:start,2900:b1,2900:p2:b1,3050:b1,3050:p2:b1,3200:b1,3200:p2:b1,3350:b1,3350:p2:b1,3500:b1,3500:p2:b1,3650:b1,3650:p2:b1,3800:b1,3800:p2:b1,3950:b1,3950:p2:b1,4100:b1,4100:p2:b1,4250:b1,4250:p2:b1,4400:b1,4400:p2:b1'

$AllCases = @(
    @{ Name='43_480p_off';        Aspect='4:3';  Res='1'; Filter='off';      Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='43_1440p_noaniso';   Aspect='4:3';  Res='3'; Filter='off';      Target='all'; Scale='2'; Aniso='off' },
    @{ Name='43_1440p_aniso';     Aspect='4:3';  Res='3'; Filter='off';      Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='169_1440p_off';      Aspect='16:9'; Res='3'; Filter='off';      Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='169_1440p_bilinear'; Aspect='16:9'; Res='3'; Filter='bilinear'; Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='169_1440p_cubic';    Aspect='16:9'; Res='3'; Filter='cubic';    Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='169_1440p_xbr_4x';   Aspect='16:9'; Res='3'; Filter='xbr';      Target='all'; Scale='4'; Aniso='on'  },
    @{ Name='169_1440p_nnedi3_2x';Aspect='16:9'; Res='3'; Filter='nnedi3';   Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='169_1440p_nnedi3_4x';Aspect='16:9'; Res='3'; Filter='nnedi3';   Target='all'; Scale='4'; Aniso='on'  },
    @{ Name='169_1440p_artcnn_2x';Aspect='16:9'; Res='3'; Filter='artcnn';   Target='all'; Scale='2'; Aniso='on'  },
    @{ Name='169_1440p_artcnn_4x';Aspect='16:9'; Res='3'; Filter='artcnn';   Target='all'; Scale='4'; Aniso='on'  }
)

if ($Configs.Count -gt 0) {
    $AllCases = $AllCases | Where-Object { $Configs -contains $_.Name }
}

foreach ($c in $AllCases) {
    $caseDir = Join-Path $OutDir $c.Name
    $cfgDir = Join-Path $caseDir 'cfg'
    New-Item -ItemType Directory -Path $cfgDir -Force | Out-Null
    $flog = Join-Path $caseDir 'framelog.csv'

    $envMap = @{
        MVC2_CONFIG                    = $cfgDir
        MVC2_RENDERER                  = 'gpu'
        MVC2_FRAMES                    = '4650'
        MVC2_PRESS                     = $MenuDc
        MVC2_SHOT                      = '1050,2760,4600'
        MVC2_SHOTVIEW                  = '1'
        MVC2_FRAMELOG                  = $flog
        MVC2_UNLOCK                    = '1'
        MVC2_ASPECT                    = $c.Aspect
        MVC2_RESOLUTION                = $c.Res
        MVC2_TEX_FILTER                = $c.Filter
        MVC2_FILTER_TARGET             = $c.Target
        MVC2_FILTER_SCALE              = $c.Scale
        MVC2_ANISO                     = $c.Aniso
        SDL_WINDOW_ACTIVATE_WHEN_SHOWN = '0'
    }
    if ($Driver -ne '') { $envMap['SDL_GPU_DRIVER'] = $Driver }

    $saved = @{}
    foreach ($k in $envMap.Keys) {
        $saved[$k] = [Environment]::GetEnvironmentVariable($k, 'Process')
        [Environment]::SetEnvironmentVariable($k, $envMap[$k], 'Process')
    }
    if ($Driver -eq '') {
        $saved['SDL_GPU_DRIVER'] = [Environment]::GetEnvironmentVariable('SDL_GPU_DRIVER', 'Process')
        Remove-Item Env:\SDL_GPU_DRIVER -ErrorAction SilentlyContinue
    }

    Push-Location $Dist
    try {
        Remove-Item 'shot_*.bmp' -Force -ErrorAction SilentlyContinue
        $p = Start-Process cmd.exe -WorkingDirectory $Dist -ArgumentList @('/c', 'start "" /min /wait mvc2dc.exe & call exit /b %ERRORLEVEL%') -WindowStyle Hidden -PassThru
        if (-not $p.WaitForExit($TimeoutSec * 1000)) {
            & taskkill /T /F /PID $p.Id 2>$null | Out-Null
            throw "Case $($c.Name) timed out after ${TimeoutSec}s"
        }
        $p.WaitForExit()
        if ($p.ExitCode -ne 0) {
            throw "Case $($c.Name) failed with exit code $($p.ExitCode)"
        }
        foreach ($sf in @('shot_1050.bmp', 'shot_2760.bmp', 'shot_4600.bmp')) {
            if (Test-Path $sf) {
                Move-Item $sf (Join-Path $caseDir $sf) -Force
            }
        }
        if (-not (Test-Path (Join-Path $caseDir 'shot_4600.bmp'))) {
            throw "Case $($c.Name) did not produce shot_4600.bmp"
        }
        $logSrc = Join-Path $cfgDir 'mvc2.log'
        if (Test-Path $logSrc) {
            Copy-Item $logSrc (Join-Path $caseDir 'mvc2.log') -Force
        }
    } finally {
        Remove-Item 'shot_*.bmp' -Force -ErrorAction SilentlyContinue
        Pop-Location
        foreach ($k in $saved.Keys) {
            [Environment]::SetEnvironmentVariable($k, $saved[$k], 'Process')
        }
        Remove-Item $cfgDir -Recurse -Force -ErrorAction SilentlyContinue
    }
    Write-Output "[test] Completed $($c.Name)"
}

# Print concise framelog benchmark summary + generate PNG comparison sheets
$SummaryPy = @"
import os, statistics, sys
out_dir = sys.argv[1]
shot_set = {int(x) for x in sys.argv[2].split(',') if x}
cases = sys.argv[3:]
hdr_line = (
    f"{'Case':<22} {'DrawMed':>8} {'DrawP95':>8} {'FightDrawMed':>12} "
    f"{'FightDrawP95':>12} {'WallFightMed':>12} {'WallFightP95':>12} "
    f"{'PeakDraw':>9} {'PeakWall':>9} {'Shot4600':>10}"
)
print(hdr_line)
def pct(arr, q):
    if not arr:
        return 0.0
    s = sorted(arr)
    return s[min(len(s) - 1, int(q * len(s)))]

for name in cases:
    cdir = os.path.join(out_dir, name)
    fl = os.path.join(cdir, 'framelog.csv')
    all_draw, fight_draw, all_wall, fight_wall = [], [], [], []
    if os.path.exists(fl):
        prev_fn, prev_wall = None, None
        with open(fl, 'r') as f:
            _ = f.readline()
            for line in f:
                parts = line.split()
                if len(parts) < 14:
                    continue
                fn = int(parts[0])
                dm = float(parts[2])
                wm = float(parts[13])
                if fn not in shot_set:
                    all_draw.append(dm)
                    if fn >= 4450:
                        fight_draw.append(dm)
                if (prev_wall is not None and fn > 1 and prev_fn == fn - 1
                        and fn not in shot_set and prev_fn not in shot_set):
                    wdt = wm - prev_wall
                    all_wall.append(wdt)
                    if fn >= 4450:
                        fight_wall.append(wdt)
                prev_fn, prev_wall = fn, wm
    s4600 = os.path.getsize(os.path.join(cdir, 'shot_4600.bmp')) if os.path.exists(os.path.join(cdir, 'shot_4600.bmp')) else 0
    print(
        f"{name:<22} {statistics.median(all_draw) if all_draw else 0:>8.3f} {pct(all_draw, 0.95):>8.3f} "
        f"{statistics.median(fight_draw) if fight_draw else 0:>12.3f} {pct(fight_draw, 0.95):>12.3f} "
        f"{statistics.median(fight_wall) if fight_wall else 0:>12.3f} {pct(fight_wall, 0.95):>12.3f} "
        f"{max(all_draw) if all_draw else 0:>9.3f} {max(all_wall) if all_wall else 0:>9.3f} {s4600:>10d}"
    )
"@
$SumFile = Join-Path $OutDir '_summary.py'
Set-Content -Path $SumFile -Value $SummaryPy -Encoding UTF8
& python $SumFile $OutDir '1050,2760,4600' @($AllCases | ForEach-Object { $_.Name })
Remove-Item $SumFile -Force -ErrorAction SilentlyContinue

foreach ($frame in @(1050, 2760, 4600)) {
    $panels = @(
        foreach ($case in $AllCases) {
            $shot = Join-Path (Join-Path $OutDir $case.Name) "shot_$frame.bmp"
            if (Test-Path -LiteralPath $shot -PathType Leaf) { "$($case.Name)=$shot" }
        }
    )
    if ($panels.Count -eq 0) { continue }
    $sheet = Join-Path $OutDir "filter_$frame.png"
    & $SheetTool --out $sheet @panels
    if ($LASTEXITCODE -ne 0) { throw "make_filter_sheet failed for frame $frame (exit $LASTEXITCODE)." }
}
