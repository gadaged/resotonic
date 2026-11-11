# One-off v0.18 preset update:
# 1) audit fixes - follow=2 on presets whose concept needs the audio chord
#    source (MIDI index 1 is UI-hidden), residual re-balanced in the noise
#    family, dead drive knobs resolved (drive lives in the wet clipper only),
#    RainChoir widths narrowed for sustained vowels.
# 2) migration - append harmSpread/autoGain (new v0.18 params) to every preset.
$ErrorActionPreference = 'Stop'
$dir = 'C:\Users\ANT\Desktop\Projects\Resotonic\Source\Presets\Data'
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)

# per-file: id -> @(oldValue, newValue); id-scoped replace only
$edits = @{
  'WarmBody'        = @{ 'drive'    = @('3', '0') }   # drive is dead at squash 0
  'PentatonicSpace' = @{ 'follow'   = @('1', '2') }   # MIDI (1) is UI-hidden -> dead
  'FollowMaj7'      = @{ 'follow'   = @('1', '2') }   # same
  'ChipArp'         = @{ 'follow'   = @('1', '2') }   # same
  'OctaveBloom'     = @{ 'follow'   = @('0', '2') }   # bloom needs tracking
  'FormantVoice'    = @{ 'follow'   = @('0', '2') }   # formants must follow the singer
  'BassEroder'      = @{ 'follow'   = @('0', '2') }   # 12 dB static chord under any bass
  'GameBoyRain'     = @{ 'residual' = @('100', '20') }
  'WhiteRain'       = @{ 'residual' = @('100', '30') }
  'NoiseSoprano'    = @{ 'residual' = @('100', '15') }
  'ChromaticWash'   = @{ 'residual' = @('100', '40') }
  'NoiseBass'       = @{ 'residual' = @('100', '25') }
  'RainChoir'       = @{ 'residual' = @('100', '20'); 'widthRoot' = @('2.0', '1.2');
                       'widthThird' = @('1.6', '1.2'); 'widthFifth' = @('1.6', '1.2') }
  'LowDroneLP'      = @{ 'drive'    = @('4', '0') }   # drive is dead at squash 0
  'BitDrone'        = @{ 'squash'   = @('0', '8') }   # make the intended drive 6 work
}
foreach ($name in $edits.Keys) {
  $path = Join-Path $dir ($name + '.xml')
  $c = [System.IO.File]::ReadAllText($path, [System.Text.Encoding]::UTF8)
  foreach ($id in $edits[$name].Keys) {
    $old = $edits[$name][$id][0]
    $new = $edits[$name][$id][1]
    $before = $c
    $c = $c -replace ('<PARAM id="' + $id + '" value="' + [regex]::Escape($old).Replace('\.', '\.') + '"/>'),
                     ('<PARAM id="' + $id + '" value="' + $new + '"/>')
    if ($c -eq $before) { Write-Host ('MISS: ' + $name + ' ' + $id + ' ' + $old) }
  }
  [System.IO.File]::WriteAllText($path, $c, $utf8NoBom)
}

# migration: every old preset gains the two v0.18 params (appended last)
foreach ($f in Get-ChildItem $dir -Filter '*.xml') {
  $c = [System.IO.File]::ReadAllText($f.FullName, [System.Text.Encoding]::UTF8)
  if ($c -notmatch 'id="harmSpread"') {
    $ins = "  <PARAM id=`"harmSpread`" value=`"0`"/>" + "`n" +
           "  <PARAM id=`"autoGain`" value=`"0`"/>" + "`n"
    $c = $c -replace '</PARAMS>', ($ins + '</PARAMS>')
    [System.IO.File]::WriteAllText($f.FullName, $c, $utf8NoBom)
    Write-Host ('migrated ' + $f.Name)
  }
}
Write-Host 'v0.18 preset update done'
