# One-off v0.9 preset update: remove the diatonic param, set crushOn
# (true only where crushMix > 0), bump the format version attribute.
$ErrorActionPreference = 'Stop'
$dir = 'C:\Users\ANT\Desktop\Projects\Resotonic\Source\Presets\Data'
$crash = @('GameBoyRain','ChipArp','BassEroder','BitDrone','TapeSquash')
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
foreach ($f in Get-ChildItem $dir -Filter '*.xml') {
  $c = [System.IO.File]::ReadAllText($f.FullName, [System.Text.Encoding]::UTF8)
  $before = $c.Length
  $c = $c -replace '<PARAMS version="0\.8\.0">', '<PARAMS version="0.9.0">'
  $c = $c -replace '(?m)^\s*<PARAM id="diatonic" value="[^"]*"/>\r?\n', ''
  $stem = [System.IO.Path]::GetFileNameWithoutExtension($f.Name)
  if ($crash -contains $stem) {
    $c = $c -replace '<PARAM id="crushOn" value="0"/>', '<PARAM id="crushOn" value="1"/>'
  } else {
    $c = $c -replace '<PARAM id="crushOn" value="1"/>', '<PARAM id="crushOn" value="0"/>'
  }
  [System.IO.File]::WriteAllText($f.FullName, $c, $utf8NoBom)
  Write-Host ($f.Name + ' len ' + $before + ' -> ' + $c.Length)
}
