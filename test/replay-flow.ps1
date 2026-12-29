param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference='Stop'
$work = (New-Item -ItemType Directory -Path (Join-Path (Split-Path (Split-Path $Exe)) ('replay-flow-' + [guid]::NewGuid()))).FullName
New-Item -ItemType HardLink -Path "$work/dnc.exe" -Target $Exe | Out-Null
Set-Content "$work/th_dnh.def" -Encoding ascii -Value 'package.script.main = flow.dnh'
Set-Content "$work/player.txt" -Encoding ascii -Value @'
#TouhouDanmakufu[Player]
#ID["pilot"]
#Title["Player"]
#Text["Test"]
@Initialize {}
@MainLoop {}
'@
Set-Content "$work/stage.txt" -Encoding ascii -Value @'
#TouhouDanmakufu[Stage]
#Title["Stage"]
#Text["Test"]
#System[""]
@Initialize {}
@MainLoop {}
'@
Set-Content "$work/flow.dnh" -Encoding ascii -Value @'
#TouhouDanmakufu[Package]
#Title["Record and play"]
#Text["Test"]
#Player["./player.txt"]
let started=false;
@Initialize {}
@MainLoop { if (!started) { started=true; Run(); } yield; }
task Run() {
  let root = GetCurrentScriptDirectory();
  ascent(pass in 0..2) {
    InitializeStageScene();
    if (pass == 1) { SetStageReplayFile(root ~ "replay/flow_replay01.dat"); }
    ascent(stage in 1..3) {
      SetStageIndex(stage);
      SetStageMainScript(root ~ "stage.txt");
      SetStagePlayerScript(root ~ "player.txt");
      StartStageScene();
      // Package work runs before stage work. The first yield starts the stage.
      loop(5) { yield; }
      let before = GetStageTimeF();
      WriteLog("before=" ~ ToString(before));
      if (IsReplay() != (pass == 1)) { WriteLog("mode failed"); }
      PauseStageScene(true);
      loop(6) { yield; }
      if (before != GetStageTimeF()) { WriteLog("pause failed"); }
      PauseStageScene(false);
      loop(4) { yield; }
      if (GetStageTimeF() != before + 4 || before != 4) { WriteLog("resume failed"); }
      TerminateStageScene();
      while(GetStageSceneState() != STAGE_STATE_FINISHED) { yield; }
      WriteLog("phase completed");
    }
    FinalizeStageScene();
    if (pass == 0) {
      if (!SaveReplay(1, "tester")) { WriteLog("save failed"); }
    }
  }
  WriteLog("flow complete");
}
'@
$run = Start-Process -FilePath "$work/dnc.exe" -WorkingDirectory $work -ArgumentList '--headless --mute=1 --frames 100' `
    -Wait -PassThru -WindowStyle Hidden -RedirectStandardOutput "$work/out.txt" -RedirectStandardError "$work/err.txt"
$log = Get-Content "$work/dnc.log" -Raw
$out = Get-Content "$work/out.txt" -Raw
if ($run.ExitCode -or $out -notmatch 'replay=1 stage=2 stage_frames=8 ' -or
    $out -notmatch 'replay_file=flow_replay01.dat' -or $log -match '(pause|resume|save|mode) failed' -or
    $log -notmatch 'flow complete' -or ([regex]::Matches($log,'phase completed')).Count -ne 4 -or
    !(Test-Path "$work/replay/flow_replay01.dat")) {
    Get-Content "$work/err.txt"
    Select-String "before=|phase completed|failed|error|line|headless" "$work/dnc.log"
    throw "Replay flow failed in $work"
}
Write-Output $out
Write-Output "Two stages recorded and replayed, pause/resume and early termination passed"
& "$PSScriptRoot/finish-fixture.ps1" -Root (Split-Path (Split-Path $Exe)) -Directory $work
