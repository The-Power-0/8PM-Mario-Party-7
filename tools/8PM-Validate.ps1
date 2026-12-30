# SPDX-License-Identifier: GPL-3.0-or-later
[CmdletBinding()]
param(
    [string]$InstallDir = $PSScriptRoot,
    [string]$GameDir,
    [string]$ModuleDir,
    [ValidateRange(15,300)][int]$GuestSeconds = 90,
    [ValidateRange(30,1800)][int]$TimeoutSeconds = 300,
    [switch]$Quick,
    [string[]]$Targets
)
$ErrorActionPreference = 'Stop'
$InstallDir = (Resolve-Path -LiteralPath $InstallDir).Path
$hostExe = Join-Path $InstallDir 'MP7NativeHost.exe'
if (-not $GameDir) { $GameDir = Join-Path $InstallDir 'user\Game' }
if (-not $ModuleDir) { $ModuleDir = Join-Path $InstallDir 'user\StaticRecompModules' }
$GameDir = (Resolve-Path -LiteralPath $GameDir).Path
$ModuleDir = (Resolve-Path -LiteralPath $ModuleDir).Path
$boot = Join-Path $GameDir 'sys\boot.bin'
$region = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($boot),0,6)
if ($region -notin @('GP7E01','GP7P01','GP7J01')) { throw "Unsupported game ID: $region" }
$module = Join-Path $ModuleDir "g${region}_recomp.dll"
$overlays = Join-Path $ModuleDir "g${region}_overlays_index.dll"
foreach ($file in @($hostExe,$module,$overlays)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Required file missing: $file. Run setup first, or specify -GameDir and -ModuleDir." }
}
$helpText = & $hostExe --help 2>&1 | Out-String
if ($helpText -notmatch '--8pm-validate') { throw 'This installation does not contain the automated validation host. Update it first.' }
$eight = @('m707dll','m777dll','m778dll','m779dll','m780dll','m781dll','m782dll','m783dll','m784dll','m789dll','m790dll','m791dll')
if (-not $Targets) {
    if ($Quick) { $Targets = @('menu','w01dll','m701dll','m707dll','m777dll') }
    else { $Targets = @('menu','w01dll','m701dll','m703dll','m720dll','m750dll','m770dll') + $eight }
}
foreach ($target in $Targets) {
    if ($target -cnotmatch '^(menu|w[0-9]{2}dll|m[0-9]{3}dll)$') { throw "Invalid target: $target" }
}
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
$root = Join-Path $InstallDir "8PM-Validation-Reports\$stamp"
$logs = Join-Path $root 'logs'
$profiles = Join-Path $root 'profiles'
New-Item -ItemType Directory -Path $logs,$profiles -Force | Out-Null
Write-Host "8PM automated validation | $region | $($Targets.Count) cases" -ForegroundColor Cyan
Write-Host "No phones or QR Controller required. Do not interact with the test windows."
$results = @()
$i = 0
foreach ($target in $Targets) {
    $i++
    $name = '{0:D2}-{1}' -f $i,$target
    $profile = Join-Path $profiles $name
    New-Item -ItemType Directory -Path $profile | Out-Null
    $stdout = Join-Path $logs "$name.stdout.txt"
    $stderr = Join-Path $logs "$name.stderr.txt"
    # Paths are Windows file paths, with no embedded quotes or trailing separators.
    $argsList = @('--8pm-validate','--game',"`"$GameDir`"",'--module',"`"$module`"",
                  '--native-overlays',"`"$overlays`"",'--user-dir',"`"$profile`"",
                  '--start-at',$target,'--seconds',"$GuestSeconds")
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $p = $null
    $status = 'FAIL'
    $exitCode = $null
    $reason = ''
    $marker = ''
    try {
        $p = Start-Process -FilePath $hostExe -ArgumentList $argsList -WorkingDirectory $InstallDir -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
        if (-not $p.WaitForExit($TimeoutSeconds * 1000)) {
            $status = 'TIMEOUT'
            $reason = 'Wall-clock limit exceeded'
            $p.Kill()
            $p.WaitForExit()
        } else {
            $p.Refresh()
            $exitCode = $p.ExitCode
            $outText = Get-Content -LiteralPath $stdout -Raw
            $errText = Get-Content -LiteralPath $stderr -Raw
            $escaped = [regex]::Escape($target)
            $m = [regex]::Match($outText, "(?m)^\[validation\] RESULT PASS target=$escaped reached=1 fields=(\d+) seats=8/8 background=(\S+) natural_handoff=NOT_TESTED\s*$")
            if ($m.Success -and [int]$m.Groups[1].Value -ge 300 -and $exitCode -eq 0 -and $errText -notmatch '\[validation\] FAIL' -and $outText -notmatch '\[validation\] FAIL') {
                $status = 'PASS'
                $marker = $m.Value.Trim()
                $reason = 'Live overlay and eight-seat guest PADRead checks'
            } else {
                $other = [regex]::Match($outText, '(?m)^\[validation\] RESULT .*')
                if ($other.Success) { $marker = $other.Value.Trim() }
                $reason = "Exit $exitCode; no complete verified live result"
            }
        }
    } catch {
        $reason = $_.Exception.Message
    } finally {
        if ($p) { if (-not $p.HasExited) { $p.Kill(); $p.WaitForExit() }; $p.Dispose() }
        $timer.Stop()
    }
    $row = [pscustomobject]@{ target=$target; status=$status; exitCode=$exitCode; seconds=[Math]::Round($timer.Elapsed.TotalSeconds,1); result=$marker; reason=$reason }
    $results += $row
    $color = if ($status -eq 'PASS') { 'Green' } else { 'Red' }
    Write-Host ("[{0}/{1}] {2,-9} {3,-7} {4,6}s {5}" -f $i,$Targets.Count,$target,$status,$row.seconds,$reason) -ForegroundColor $color
    $results | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $root 'results.json') -Encoding UTF8
}
$summary = [pscustomobject]@{
    version=1; gameId=$region; created=(Get-Date -Format o); cases=$results;
    passed=@($results | Where-Object status -eq 'PASS').Count;
    failed=@($results | Where-Object status -ne 'PASS').Count;
    limitations=@('SDL virtual devices only; not QR Controller network or phone transport',
                  'Direct-start overlay tests; not complete board-to-minigame transition or game completion',
                  'Standard minigames verify active and inactive partner routing, not eight independent in-game players',
                  'Null renderer: no visual, audio or performance correctness assertion')
}
$summary | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $root 'summary.json') -Encoding UTF8
$zip = "$root.zip"
Compress-Archive -Path (Join-Path $root 'summary.json'),(Join-Path $root 'results.json'),$logs -DestinationPath $zip
Write-Host "Result: $($summary.passed)/$($Targets.Count) passed. Report: $zip" -ForegroundColor Cyan
if ($summary.failed -gt 0) { exit 1 }
exit 0
