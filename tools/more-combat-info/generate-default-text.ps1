param([switch]$Check)
# Single source for the embedded English fallback: lang/en-US.ini.
# -Check fails when src/more_combat_info/default_text.h is out of sync.
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$ini=[IO.File]::ReadAllText((Join-Path $root 'lang/en-US.ini'),[Text.Encoding]::UTF8).Replace("`r`n","`n")
$prefix='#pragma once'+"`n"+
    ''+"`n"+
    'namespace MoreCombatInfo { inline constexpr char defaultEnglish[] = R"MCI_TEXT('+"`n"
$suffix="`n"+')MCI_TEXT"; }'+"`n"
$content=$prefix+$ini+$suffix
$target=Join-Path $root 'src/more_combat_info/default_text.h'
if($Check){
    if(!(Test-Path -LiteralPath $target -PathType Leaf)){throw ('Missing '+$target)}
    $current=[IO.File]::ReadAllText($target,[Text.Encoding]::UTF8).Replace("`r`n","`n")
    if($current -ne $content){throw 'default_text.h is out of sync with lang/en-US.ini; run tools/more-combat-info/generate-default-text.ps1'}
    Write-Output 'default_text.h matches lang/en-US.ini'
    return
}
[IO.File]::WriteAllText($target,$content,(New-Object Text.UTF8Encoding($false)))
Write-Output ('Updated '+$target)
