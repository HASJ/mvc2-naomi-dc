<#
.SYNOPSIS
  Headless check of Ken's dash cancels out of specials and hypers (src/s_pl27.c, include/pl27_dash.h): runs the PC
  port with MVC2_KEN_DASH_TRACE=1 and prints the KENDASH lines of mvc2.log.

.DESCRIPTION
  The run is hop_trace.ps1's (minimized, unfocused, its own config folder; .agent/rules/headless-test.md): its -Menu
  route with -Point 27 puts Ken against Cable, the fight under way by frame 4500. Build and install first
  (cmake --build ports/build; cmake --install ports/build --prefix ports/build-dist).

  -Press   the MVC2_PRESS string for the fight: [n][+dur]:[p1:|p2:]key,...  (b1 LP, b2 HP, b4 LK, b5 HK, dash)
  -Frames  MVC2_FRAMES, the run's length in frames
  -Gauge   MVC2_KEN_DASH_GAUGE=1: Ken's side starts with a full gauge (5 levels, 720 points) to pay from
  -Disc    the game data's folder (MVC2_DC_DISC), for a build-dist with no disc folder of its own (a worktree's)
  -Shots   optional MVC2_SHOT frames (shot_n.bmp in build-dist)

  A KENDASH line: f the frame; ev what happened (below); kind 0 neither, 1 combo, 2 guard string; cost in gauge
  points (144 a level); gauge the side's points, after the payment on a paid line; combo and guard the dash cancels
  counted before this line's own; act and sp Ken's act_st and pl_sp_type; contact the SP_CONTACT_ bits; hits his
  combo count; em_guard the opponent's guard_cnt; em_dm whether the opponent is being hit.
    paid         a dash cancel went through and took cost
    no-count     refused: the combo has had its three, or the guard string its one
    no-gauge     refused: the gauge is short of cost
    combo-end    the game ended the combo (combo_reset): the combo's count is cleared
    combo-off    cleared by the once-a-frame check, no combo under way
    guard-start  the opponent guarded a hit out of guard stun, a new guard string: the string's count is cleared
    guard-off    cleared by the once-a-frame check, the opponent out of guard stun

.NOTES
  Recipes and results (v0.6.25.30.0), all with -Gauge unless said. MVC2_PRESS counts host frames, about 1.2 game
  frames each. P1 walks up with '4500+110:right'; P2 guards crouching with '4600+500:p2:down,4600+500:p2:right'.
  A "loop" repeats its keys every period, t being each start.
  - Shouryuuken loop, period 12 from 4640: 't+2:right,(t+2)+3:down,(t+3)+3:right,(t+4)+2:b1,(t+7)+2:dash,(t+10)+1:dash'
      on hit       paid kind=1 cost=48 (720 to 672); combo-end clears the count when Cable recovers (he is sent
                   across the screen, so the loop doesn't combo)
      guarded      paid kind=2 cost=144 (720 to 576); the next Shouryuuken guarded in the same guard stun: no-count;
                   guard-off when the guard stun ends, and the cancel is paid again
      guarded, without -Gauge (the round's own level, 160 points): paid 144, then no-gauge at 35 points
  - Hadouken loop, period 14: 't+2:down,(t+1)+3:right,(t+2)+2:b1,(t+11)+1:dash,(t+13)+1:dash'
      mid-screen from 4640: paid kind=1 at combo=0, 1 and 2, the combo drops (pushback), then every cancel is
                   paid kind=0 cost=48 with no count: the shot is out and nothing is under way
      in the corner ('4500+340:right,4500+320:p2:right', loop from 4860): paid kind=1 cost=48 three times
                   (combo=0, 1, 2), then no-count from the fourth on while the hits go on (each Hadouken follows
                   the last with no dash); combo-end clears the count
  - Shouryuu Reppa 't+2:down,(t+1)+3:right,(t+2)+2:b1,(t+2)+2:b2' with 'dash' every 2 frames from t+8:
      guarded at 4640   paid kind=2 cost=144 (720, less the hyper's level, to 432)
      on hit at 4820    paid kind=1 cost=144 (to 144), P2's guard keys ending at 4770
#>
param(
    [Parameter(Mandatory = $true)][string]$Press,
    [int]$Frames = 5200,
    [switch]$Gauge,
    [string]$Disc = '',
    [string]$Shots = ''
)

$ErrorActionPreference = 'Stop'
$log = Join-Path ([System.IO.Path]::GetTempPath()) ('ken_dash_' + [System.Guid]::NewGuid().ToString('N') + '.log')
$prevDisc = $env:MVC2_DC_DISC
$env:MVC2_KEN_DASH_TRACE = '1'
if ($Gauge) { $env:MVC2_KEN_DASH_GAUGE = '1' } else { Remove-Item Env:\MVC2_KEN_DASH_GAUGE -ErrorAction SilentlyContinue }
if ($Disc -ne '') { $env:MVC2_DC_DISC = (Resolve-Path $Disc).Path }
$lines = @()
try {
    # hop_trace.ps1 prints its jump rows, or says there were none: neither matters here
    & (Join-Path $PSScriptRoot 'hop_trace.ps1') -Menu -Point 27 -Press $Press -Frames $Frames -Shots $Shots -LogOut $log | Out-Null
    if (-not (Test-Path $log)) { Write-Error 'the run left no mvc2.log'; exit 1 }
    $lines = @(Select-String -Path $log -Pattern 'KENDASH .*$' | ForEach-Object { $_.Matches[0].Value })
} finally {
    Remove-Item Env:\MVC2_KEN_DASH_TRACE, Env:\MVC2_KEN_DASH_GAUGE -ErrorAction SilentlyContinue
    if ($null -eq $prevDisc) { Remove-Item Env:\MVC2_DC_DISC -ErrorAction SilentlyContinue } else { $env:MVC2_DC_DISC = $prevDisc }
    Remove-Item $log -Force -ErrorAction SilentlyContinue
}

if (-not $lines.Count) { Write-Output 'no KENDASH lines (is the build installed, did the run reach a fight, did Ken cancel anything?)'; exit 2 }
$lines
