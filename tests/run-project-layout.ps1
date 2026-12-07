$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
. (Join-Path $root 'tools/build/project-items.ps1')
$script:checks=0
function Require([bool]$Condition,[string]$Message){if(!$Condition){throw $Message};$script:checks++}
$project=Join-Path $root 'MoreCombatInfo.vcxproj'
$more=@(Get-LabProjectSources $project)
$projects=@(Get-ChildItem -LiteralPath $root -File -Filter '*.vcxproj')
Require ($projects.Count -eq 1 -and $projects[0].Name -eq 'MoreCombatInfo.vcxproj') 'Expected the MoreCombatInfo project only'
Require ($more.Count -eq 27) 'Unexpected MoreCombatInfo dependency count'
[xml]$filters=Get-Content -LiteralPath (Join-Path $root 'MoreCombatInfo.vcxproj.filters') -Raw
$filteredSources=@($filters.Project.ItemGroup.ClCompile | Where-Object {$_.Include} | ForEach-Object {$_.Include})
Require (@(Compare-Object $more $filteredSources).Count -eq 0) 'Visual Studio filters differ from MoreCombatInfo compile sources'
Require (@($more|Group-Object|Where-Object{$_.Count -gt 1}).Count -eq 0) 'Duplicate translation unit'
Require (@($more|Group-Object {[IO.Path]::GetFileNameWithoutExtension($_)}|Where-Object{$_.Count -gt 1}).Count -eq 0) 'Object filename collision'
foreach($file in $more){
 Require (Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf) ('Missing source: '+$file)
 Require ($file -match '^(src|libs)[\\/]') ('Source outside the public product tree: '+$file)
}
foreach($required in @('src\distance\process_reader.cpp','src\charge_time\attack_prediction.cpp','src\charge_time\attack_names.cpp','src\charge_time\attack_trace.cpp')){
 Require ($required -in $more) ('Required read-only source missing: '+$required)
}
[xml]$shared=Get-Content -LiteralPath (Join-Path $root 'tools/build/shared-hud.props') -Raw
Require (@($shared.Project.ItemGroup.ClCompile|Where-Object {$_.FloatingPointModel -eq 'Strict'}).Count -eq 6) 'Strict floating point settings lost'
foreach($file in Get-ChildItem -LiteralPath (Join-Path $root 'src') -File -Recurse | Where-Object {$_.Extension -in '.cpp','.h'}){
 $source=[IO.File]::ReadAllText($file.FullName)
 foreach($match in [regex]::Matches($source,'(?m)^\s*#\s*include\s*"([^"]+)"')){
  $include=[IO.Path]::GetFullPath((Join-Path $file.DirectoryName $match.Groups[1].Value))
  Require (Test-Path -LiteralPath $include -PathType Leaf) ('Broken include in '+$file.FullName)
 }
 Require ($source -notmatch '\b(?:WriteProcessMemory|CreateRemoteThread|VirtualAllocEx|QueueUserAPC|SetWindowsHookEx[AW]?|NtWriteVirtualMemory)\b') ('Write/injection API in public source: '+$file.Name)
}
$entry=[IO.File]::ReadAllText((Join-Path $root 'src/more_combat_info/entry.cpp'))
$body=$entry.Substring($entry.IndexOf('BOOL WINAPI DllMain'))
Require ($body -notmatch '\b(CreateThread|initialize|cleanup|inspect|load|shutdown)\b') 'MoreCombatInfo loader entry has side effects'
$language=[IO.File]::ReadAllBytes((Join-Path $root 'lang/en-US.ini'))
Require (@($language|Where-Object {$_ -gt 127}).Count -eq 0) 'More Combat Info language resource is not English/ASCII'
# Parse maintained PowerShell entry points without invoking their operations.
foreach($file in Get-ChildItem -LiteralPath (Join-Path $root 'tests'),(Join-Path $root 'tools') -Recurse -Filter '*.ps1'){
 $tokens=$null;$errors=$null
 [void][Management.Automation.Language.Parser]::ParseFile($file.FullName,[ref]$tokens,[ref]$errors)
 Require ($errors.Count -eq 0) ('PowerShell parse error: '+$file.FullName+' '+($errors.Message -join '; '))
}
Write-Output ('Project layout: {0} checks; MoreCombatInfo={1} translation units; no game access.' -f $script:checks,$more.Count)
