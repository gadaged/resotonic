# Offline audit of the factory presets (run: powershell -File preset_check.ps1).
# Every Data/*.xml must carry exactly the 51 parameter ids (v0.9 + v0.12
# residual + v0.15 squashTrigPitch + v0.18 harmSpread/autoGain) with values in
# the parameter ranges of createParameterLayout(). Exits 1 on any problem.

$ErrorActionPreference = 'Stop'
$dataDir = Join-Path $PSScriptRoot '..\Source\Presets\Data'

$expected = @(
 'root','octave','scale','chord','follow',
 'gainRoot','gainThird','gainFifth','gainSeventh',
 'fineRoot','fineThird','fineFifth','fineSeventh',
 'widthRoot','widthThird','widthFifth','widthSeventh',
 'overtones','harmonics','rolloff','width',
 'output','mix',
 'drive','squash','shape','bias','makeup',
 'sync','rate','attack','release',
 'crushBits','crushRate','crushMix','crushPos',
 'filterType','filterFreq','filterQ',
 'allOct','allOctRoot','allOctThird','allOctFifth','allOctSeventh',
 'squashOn','crushOn',
 'target','residual','squashTrigPitch',
 'harmSpread','autoGain')

$ranges = @{
 'root'=@(0,11); 'octave'=@(1,6); 'scale'=@(0,14); 'chord'=@(0,12); 'follow'=@(0,2)
 'gainRoot'=@(-24,24); 'gainThird'=@(-24,24); 'gainFifth'=@(-24,24); 'gainSeventh'=@(-24,24)
 'fineRoot'=@(-50,50); 'fineThird'=@(-50,50); 'fineFifth'=@(-50,50); 'fineSeventh'=@(-50,50)
 'widthRoot'=@(0.25,4); 'widthThird'=@(0.25,4); 'widthFifth'=@(0.25,4); 'widthSeventh'=@(0.25,4)
 'overtones'=@(-24,24); 'harmonics'=@(1,10); 'rolloff'=@(0,24); 'width'=@(0.3,3)
 'output'=@(-24,24); 'mix'=@(0,100)
 'drive'=@(0,24); 'squash'=@(0,36); 'shape'=@(0,1); 'bias'=@(-1,1); 'makeup'=@(0,24)
 'sync'=@(0,2); 'rate'=@(0,16); 'attack'=@(1,200); 'release'=@(10,2000)
 'crushBits'=@(1,16); 'crushRate'=@(500,48000); 'crushMix'=@(0,100); 'crushPos'=@(0,1)
 'filterType'=@(0,3); 'filterFreq'=@(20,20000); 'filterQ'=@(0.5,8)
 'allOct'=@(0,1); 'allOctRoot'=@(0,1); 'allOctThird'=@(0,1); 'allOctFifth'=@(0,1); 'allOctSeventh'=@(0,1)
 'squashOn'=@(0,1); 'crushOn'=@(0,1)
 'target'=@(0,2); 'residual'=@(0,100); 'squashTrigPitch'=@(0,1)
 'harmSpread'=@(0,1); 'autoGain'=@(0,1) }

$fail = 0
$files = Get-ChildItem $dataDir -Filter '*.xml' | Sort-Object Name
foreach ($f in $files) {
  [xml]$x = Get-Content $f.FullName -Raw -Encoding UTF8
  $params = @($x.PARAMS.PARAM)
  $ids = @($params | ForEach-Object { $_.id })
  $problems = @()

  if ($params.Count -ne $expected.Count) { $problems += ('param count ' + $params.Count + ' != ' + $expected.Count) }
  $dupes = @($ids | Group-Object | Where-Object { $_.Count -gt 1 })
  if ($dupes.Count -gt 0) { $problems += ('duplicate ids: ' + (($dupes | ForEach-Object { $_.Name }) -join ',')) }
  foreach ($e in $expected) { if ($ids -notcontains $e) { $problems += ('missing ' + $e) } }
  foreach ($p in $params) {
    if ($expected -notcontains $p.id) { $problems += ('unknown id ' + $p.id); continue }
    $v = [double]::Parse($p.value, [System.Globalization.CultureInfo]::InvariantCulture)
    $r = $ranges[$p.id]
    if ($null -eq $r) { $problems += ('no range for ' + $p.id); continue }
    if ($v -lt $r[0] -or $v -gt $r[1]) { $problems += ($p.id + '=' + $p.value + ' out of range') }
  }

  if ($problems.Count -eq 0) {
    Write-Host ('  [OK]   ' + $f.Name)
  } else {
    Write-Host ('  [FAIL] ' + $f.Name + ': ' + ($problems -join '; '))
    $script:fail++
  }
}

if ($files.Count -ne 41) { Write-Host ('  [FAIL] expected 41 preset files, found ' + $files.Count); $fail++ }

if ($fail -eq 0) {
  Write-Host ('ALL PRESETS OK (' + $files.Count + ' files x ' + $expected.Count + ' params)')
  exit 0
} else {
  Write-Host ($fail.ToString() + ' problem(s) found')
  exit 1
}
