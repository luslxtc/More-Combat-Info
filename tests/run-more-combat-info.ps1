param([ValidateSet('Debug','Release')][string]$Configuration='Debug')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$obj=Join-Path $root ('obj/MoreCombatInfoTests/'+$Configuration)
$bin=Join-Path $root ('bin/OfflineTests/MoreCombatInfo/'+$Configuration)
New-Item -ItemType Directory -Force -Path $obj,$bin,(Join-Path $root 'build-logs')|Out-Null
$runtime=if($Configuration -eq 'Debug'){'/MDd'}else{'/MD'}
$optimization=if($Configuration -eq 'Debug'){'/Od'}else{'/O2'}
$sources=@(
 'tests/more_combat_info_test.cpp',
 'src/more_combat_info/frontend.cpp',
 'src/more_combat_info/ui_model.cpp',
 'src/more_combat_info/strings.cpp',
 'src/more_combat_info/diagnostics/diagnostics.cpp',
 'src/charge_time/attack_prediction.cpp',
 'src/charge_time/attack_names.cpp',
 'src/charge_time/attack_trace.cpp',
 'src/combat_snapshot/snapshot_builder.cpp',
 'src/distance/distance.cpp',
 'src/distance/process_reader.cpp',
 'src/distance/image_identity.cpp',
 'src/damage_retention/retention.cpp',
 'src/combat_math/range_damage.cpp',
 'src/combat_math/hit_path.cpp',
 'src/combat_math/perk_range.cpp',
 'src/combat_math/damage_prediction.cpp',
 'src/combat_math/attack_bonuses.cpp'
)
$arguments=@('/nologo','/std:c++17','/EHsc','/W4','/WX','/fp:strict','/DMORE_DIAGNOSTICS_TEST','/DMORE_COMBAT_INFO_BUILD',$runtime,$optimization,
 ('/I"'+$root+'"'),('/Fo"'+$obj+'/"'),('/Fe"'+(Join-Path $bin 'more-combat-info-test.exe')+'"'))
foreach($source in $sources){$arguments+='"'+ (Join-Path $root $source) + '"'}
$arguments+='bcrypt.lib','version.lib'
$rsp=Join-Path $obj 'build.rsp'
[IO.File]::WriteAllLines($rsp,$arguments,[Text.UTF8Encoding]::new($false))
. (Join-Path $PSScriptRoot '../tools/build/visual-studio.ps1')
$vcvars=(Get-LabVisualStudio).VcVars64
$batch=Join-Path $obj 'build.cmd'
$log=Join-Path $root ('build-logs/more-combat-info-'+$Configuration.ToLowerInvariant()+'.build.log')
[IO.File]::WriteAllLines($batch,@('@echo off',('call "'+$vcvars+'" >nul'),
 'if errorlevel 1 exit /b %errorlevel%',('cl @"'+$rsp+'" >"'+$log+'" 2>&1'),
 'exit /b %errorlevel%'),[Text.Encoding]::ASCII)
& $env:ComSpec /d /c $batch
if($LASTEXITCODE -ne 0){Get-Content -LiteralPath $log;throw 'More Combat Info test build failed'}
$diagnosticDirectory=Join-Path $root ('build-logs/more-combat-info-test-'+$Configuration.ToLowerInvariant()+'-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $diagnosticDirectory|Out-Null
$output=& (Join-Path $bin 'more-combat-info-test.exe') $root $diagnosticDirectory 2>&1
$output|Tee-Object -FilePath (Join-Path $root ('build-logs/more-combat-info-'+$Configuration.ToLowerInvariant()+'.test.log'))
if($LASTEXITCODE -ne 0){throw 'More Combat Info tests failed'}
$file=Get-ChildItem -LiteralPath $diagnosticDirectory -File -Filter '*.jsonl'|Select-Object -First 1
if(!$file){throw 'Diagnostic JSONL missing'}
$line=Get-Content -LiteralPath $file.FullName -Encoding UTF8|Select-Object -First 1
$row=$line|ConvertFrom-Json
$required=@('player_target_weapon','selected_body_part','weapon_discriminator','attack_context',
 'projectile_count','strict_a_m','seeds','additive_contributions','multiplicative_factors',
 'body_part_modifiers','resistance_contributions','image_validation','memory_reads','guards',
 'sampling','errors')
foreach($key in $required){if($row.PSObject.Properties.Name -notcontains $key){throw ('Diagnostic JSONL group missing: '+$key)}}
if($row.failure_reason -ne 'synthetic failure reason'){throw 'Diagnostic JSONL failure_reason missing or unexpected'}
if($row.player_target_weapon.PSObject.Properties.Name -notcontains 'identity_valid'){throw 'Diagnostic JSONL identity_valid missing'}
if($row.player_target_weapon.identity_valid -ne $false){throw 'Diagnostic JSONL expected an invalid identity in the synthetic fixture'}
if($null -ne $row.player_target_weapon.target){throw 'Diagnostic JSONL logged a target for an invalid identity'}
if(!$row.poll_latency -or @($row.poll_latency.with_target.buckets).Count -ne 8 -or
   @($row.poll_latency.without_target.buckets).Count -ne 8 -or
   @($row.poll_latency.bucket_edges_us).Count -ne 7){throw 'Diagnostic JSONL poll_latency is invalid'}
if($row.event -ne 'more_combat_snapshot'){throw 'Diagnostic JSONL event name is invalid'}
if($row.image_validation.game_version -ne '1.7.28.11'){throw 'Diagnostic JSONL game version is invalid'}
if($row.schema -ne 2 -or $row.display_groups.Count -ne 35){throw 'Diagnostic UI/log field parity is incomplete'}
if($row.selected_passes.a -ne 'strict' -or $row.selected_passes.m -ne 'estimate'){throw 'Independent A/M provenance lost'}
if(($row.additive_contributions | Where-Object {$_.id -eq 'seed'}).value -ne 2){throw 'Logged A contributions use the wrong pass'}
if(($row.multiplicative_factors | Where-Object {$_.id -eq 'ep35'}).value -ne 4){throw 'Logged M contributions use the wrong pass'}
if($null -ne $row.guards.consistent){throw 'Unverified Guards were reported as consistent'}
if(!$row.utc -or !$row.tick_ms){throw 'Diagnostic timestamps missing'}
Write-Output ('More Combat Info diagnostic JSONL: 16 groups; '+$file.FullName)
& (Join-Path $root 'tools/more-combat-info/generate-default-text.ps1') -Check
