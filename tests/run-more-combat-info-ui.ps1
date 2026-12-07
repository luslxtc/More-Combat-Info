param([ValidateSet('Debug','Release')][string]$Configuration='Release')
$ErrorActionPreference='Stop'
$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$obj=Join-Path $root ('obj/MoreCombatInfoUiTests/'+$Configuration)
$bin=Join-Path $root ('bin/OfflineTests/MoreCombatInfoUi/'+$Configuration)
New-Item -ItemType Directory -Force -Path $obj,$bin,(Join-Path $root 'build-logs')|Out-Null
$runtime=if($Configuration -eq 'Debug'){'/MDd'}else{'/MD'}
$optimization=if($Configuration -eq 'Debug'){'/Od'}else{'/O2'}
$sources=@(
 'tests/more_combat_info_ui_test.cpp',
 'src/more_combat_info/ui.cpp',
 'src/more_combat_info/ui_model.cpp',
 'src/more_combat_info/diagnostics/diagnostics.cpp',
 'src/more_combat_info/strings.cpp',
 'src/runtime/d3d11_ui.cpp',
 'src/charge_time/attack_prediction.cpp',
 'src/charge_time/attack_names.cpp',
 'src/charge_time/attack_trace.cpp',
 'src/distance/distance.cpp',
 'src/damage_retention/retention.cpp',
 'src/combat_math/range_damage.cpp',
 'src/combat_math/hit_path.cpp',
 'src/combat_math/perk_range.cpp',
 'src/combat_math/damage_prediction.cpp',
 'src/combat_math/attack_bonuses.cpp',
 'libs/imgui/imgui.cpp',
 'libs/imgui/imgui_draw.cpp',
 'libs/imgui/imgui_tables.cpp',
 'libs/imgui/imgui_widgets.cpp',
 'libs/imgui/backends/imgui_impl_dx11.cpp'
)
$arguments=@('/nologo','/std:c++17','/EHsc','/W4','/WX','/fp:strict',$runtime,$optimization,
 '/DMORE_COMBAT_INFO_BUILD','/DMORE_COMBAT_INFO_UI_TEST','/DUNICODE','/D_UNICODE',('/I"'+$root+'"'),('/I"'+$root+'/libs"'),
 ('/Fo"'+$obj+'/"'),('/Fe"'+(Join-Path $bin 'more-combat-info-ui-test.exe')+'"'))
foreach($source in $sources){$arguments+='"'+ (Join-Path $root $source) + '"'}
$arguments+=@('user32.lib','gdi32.lib','kernel32.lib','d3d11.lib','dxgi.lib','d3dcompiler.lib')
$rsp=Join-Path $obj 'build.rsp'
[IO.File]::WriteAllLines($rsp,$arguments,[Text.UTF8Encoding]::new($false))
. (Join-Path $PSScriptRoot '../tools/build/visual-studio.ps1')
$vcvars=(Get-LabVisualStudio).VcVars64
$batch=Join-Path $obj 'build.cmd'
$log=Join-Path $root ('build-logs/more-combat-info-ui-'+$Configuration.ToLowerInvariant()+'.build.log')
[IO.File]::WriteAllLines($batch,@('@echo off',('call "'+$vcvars+'" >nul'),
 'if errorlevel 1 exit /b %errorlevel%',('cl @"'+$rsp+'" >"'+$log+'" 2>&1'),
 'exit /b %errorlevel%'),[Text.Encoding]::ASCII)
& $env:ComSpec /d /c $batch
if($LASTEXITCODE -ne 0){Get-Content -LiteralPath $log;throw 'More Combat Info UI test build failed'}
$output=& (Join-Path $bin 'more-combat-info-ui-test.exe') $root 2>&1
$output|Tee-Object -FilePath (Join-Path $root ('build-logs/more-combat-info-ui-'+$Configuration.ToLowerInvariant()+'.test.log'))
if($LASTEXITCODE -ne 0){throw 'More Combat Info UI tests failed'}
