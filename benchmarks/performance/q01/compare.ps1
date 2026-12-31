param(
  [string]$Candidate = "$PSScriptRoot/../../../build/bench/task_benchmark.exe",
  [string]$Rust = "$PSScriptRoot/../../../build/gpui-reference/target/release",
  [string]$Destination = "$PSScriptRoot/../../../build/behavior-$(Get-Date -Format yyyyMMdd-HHmmss)",
  [ValidateRange(1,100)][int]$Rounds = 12
)
$ErrorActionPreference = 'Stop'
$cpp = (Resolve-Path $Candidate).Path
$scroll = (Resolve-Path "$Rust/q01-reference.exe").Path
$behaviors = (Resolve-Path "$Rust/behaviors.exe").Path
$expected = @{
  scroll = 'rows=9689056168046628128'
  dashboard = 'signature=15586430186592685440'
  split = 'signature=17930340164374585344'
}
$outDir = (New-Item -ItemType Directory -Path $Destination).FullName
Get-FileHash $cpp,$scroll,$behaviors | Format-List | Out-File "$outDir/binaries.txt"
Get-CimInstance Win32_VideoController | Select-Object Name,DriverVersion | ConvertTo-Json | Set-Content "$outDir/display.json"
powercfg.exe /getactivescheme > "$outDir/power.txt"
$cases = 'scroll','dashboard','split'
$all = @()
$csvOptions = @{}
if ($PSVersionTable.PSVersion.Major -lt 6) { $csvOptions.NoTypeInformation = $true }
for ($round=1; $round -le $Rounds; $round++) {
  $order = if ($round % 4 -in 1,0) { 'cpp','rust' } else { 'rust','cpp' }
  for ($j=0; $j -lt 3; $j++) {
    $case = $cases[($round-1+$j)%3]
    foreach ($lang in $order) {
      $p = New-Object System.Diagnostics.Process
      try {
        $p.StartInfo.FileName = if ($lang -eq 'cpp') { $cpp } elseif ($case -eq 'scroll') { $scroll } else { $behaviors }
        if ($lang -eq 'cpp' -or $case -ne 'scroll') { $p.StartInfo.Arguments = "--reference-$case" }
        $p.StartInfo.UseShellExecute = $false
        $p.StartInfo.CreateNoWindow = $true
        $p.StartInfo.RedirectStandardOutput = $true
        $p.StartInfo.RedirectStandardError = $true
        if (!$p.Start()) { throw 'Failed to launch' }
        $stdout = $p.StandardOutput.ReadToEndAsync()
        $stderr = $p.StandardError.ReadToEndAsync()
        $peak = 0L
        while (!$p.WaitForExit(100)) {
          try { $p.Refresh(); $peak = [math]::Max($peak,$p.PeakWorkingSet64) }
          catch { if (!$p.HasExited) { throw } }
        }
        $result = $stdout.Result.Trim()
        $stderr.Result | Set-Content "$outDir/$round-$case-$lang.log"
        "$round $case $lang $result" | Add-Content "$outDir/raw.txt"
        $pattern = '^' + $expected[$case] + ' p50=([\d.]+) p95=([\d.]+) p99=([\d.]+) max=([\d.]+)$'
        if ($p.ExitCode -ne 0 -or $result -notmatch $pattern) { throw "Failed $case $lang $result" }
        $a,$b,$c,$m = 1..4 | ForEach-Object { [double]::Parse($Matches[$_],[cultureinfo]::InvariantCulture) }
        if ($a -le 0 -or $a -gt $b -or $b -gt $c -or $c -gt $m -or $peak -le 0) { throw 'Invalid measurements' }
        if ($lang -eq 'cpp' -and ([regex]::Matches($stderr.Result,'hardware hr=0 ').Count -ne 2)) { throw 'Expected two hardware devices' }
        $all += [pscustomobject]@{
          round=$round; workload=$case; program=$lang; first=$order[0]
          p50=$a; p95=$b; p99=$c; maximum=$m; peak_MiB=($peak/1MB)
        }
        $all | Export-Csv "$outDir/runs.csv" @csvOptions
      } finally { $p.Dispose() }
    }
  }
  Write-Output "Completed round $round of $Rounds"
}
Write-Output $outDir
