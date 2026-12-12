param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'
$layout = Get-Content -Raw (Join-Path $ProjectRoot 'Source/Parameters.cpp')
$header = Get-Content -Raw (Join-Path $ProjectRoot 'Source/Parameters.h')
$identifiers = @{}
foreach ($match in [regex]::Matches($header, '(\w+)\s*=\s*"([^"]+)"\s*;')) {
    $identifiers[$match.Groups[1].Value] = $match.Groups[2].Value
}
$expected = @(
    foreach ($match in [regex]::Matches($layout, '(?:ParameterID\s*\{\s*|addFloat\s*\(\s*)ids::(\w+)')) {
        $symbol = $match.Groups[1].Value
        if (-not $identifiers.ContainsKey($symbol)) { throw "Missing ID for $symbol" }
        $identifiers[$symbol]
    }
)
$expected = @($expected | Sort-Object -Unique)
if ($expected.Count -ne 61) { throw "Expected 61 parameter IDs, got $($expected.Count)" }

$presets = @(Get-ChildItem (Join-Path $ProjectRoot 'Source/Presets/Data') -Filter '*.xml')
if ($presets.Count -ne 43) { throw "Expected 43 factory presets, got $($presets.Count)" }
$active = 0
foreach ($preset in $presets) {
    [xml]$doc = Get-Content -Raw $preset.FullName
    $parameters = @{}
    foreach ($parameter in $doc.SelectNodes('/PARAMS/PARAM')) {
        $id = $parameter.GetAttribute('id')
        if ($parameters.ContainsKey($id)) { throw "$($preset.Name) has duplicate parameter $id" }
        $parameters[$id] = $parameter.GetAttribute('value')
    }
    $different = @(Compare-Object -ReferenceObject $expected -DifferenceObject @($parameters.Keys))
    if ($different.Count -gt 0) { throw "$($preset.Name) has missing or unexpected parameters" }
    if ($parameters.filterType -notin @('1', '2', '3') -or $parameters.filterOn -notin @('0', '1')) {
        throw "$($preset.Name) has an invalid filter type or switch"
    }
    $active += [int]$parameters.filterOn
}
if ($active -ne 11) { throw "Expected 11 enabled factory filters, got $active" }
Write-Host 'PASS: 43 presets, 61 parameters each, 11 filters enabled'
