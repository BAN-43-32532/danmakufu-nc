#Requires -Version 7.2
param([Parameter(Mandatory)][string]$Baseline,[string]$Candidate="$PSScriptRoot/../build/bin/dnc.exe",[ValidateRange(1,2147483647)][int]$Rounds=5,[ValidateSet('async','sync','off')][string]$Jit='async')
$ErrorActionPreference='Stop'
$env:DNC_NO_UPDATE='1'
$root=(New-Item -ItemType Directory "$PSScriptRoot/../build/script-bench-$([guid]::NewGuid())").FullName
$programs=[ordered]@{
 numeric='@Initialize { let x=0; loop(2000000){ x=x+2; x=x*0.5; x=x*2; } assert(x==4000000,"numeric"); } @MainLoop {yield;}'
 array='@Initialize { let a=[1,2,3,4]; let b=a; loop(1000000){ a[0]=a[0]+1; a[1]=a[0]+1; } assert(a[1]==1000002 && b[0]==1,"array"); } @MainLoop {yield;}'
 tasks='let total=0; let ticks=0; task Step(){ loop(1000){total++;yield;} } @Initialize {loop(1000){ Step(); }} @MainLoop {ticks++; if(ticks==1002){assert(total==1000000,"tasks");} yield;}'
}
$paths=@{old=$Baseline;new=$Candidate}
foreach($name in $programs.Keys){
 foreach($version in 'old','new'){
  $dir=(New-Item -ItemType Directory "$root/$name/$version" -Force).FullName
  Set-Content "$dir/th_dnh.def" 'package.script.main=test.dnh' -Encoding ascii
  Set-Content "$dir/test.dnh" ("#TouhouDanmakufu[Package]`r`n"+$programs[$name]) -Encoding ascii
  Copy-Item -LiteralPath $paths[$version] -Destination "$dir/dnc.exe"
 }
 $frames=if($name -eq 'tasks'){1010}else{3}
 foreach($round in 0..$Rounds){
  $order=if($round%2){'new','old'}else{'old','new'}
  foreach($version in $order){
   if(Get-Process ninja,lto1,cc1plus -ErrorAction SilentlyContinue){throw 'Concurrent build'}
   $dir="$root/$name/$version"
   $stem="$dir/$version-$round"
   $run=Start-Process -FilePath "$dir/dnc.exe" -WorkingDirectory $dir -WindowStyle Hidden -ArgumentList "--headless --mute=1 --frames $frames --profile --jit=$Jit" -PassThru -Wait -RedirectStandardOutput "$stem.out" -RedirectStandardError "$stem.err"
   $line=Get-Content "$stem.err" -Raw
   if($run.ExitCode -or $line -notmatch 'vm_bytecode=([0-9.]+)'){throw "$stem exit=$($run.ExitCode) $line"}
   "$name $version $round $($Matches[1])"
  }
 }
}
"output=$root"
