param(
    [ValidateSet('Debug','Release')][string]$Configuration='Debug',
    [string]$VisualStudioRoot
)
$ErrorActionPreference='Stop'
$workspace=Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $workspace
. (Join-Path $workspace 'tools/build/project-items.ps1')
$active=@(Get-LabProjectSources (Join-Path $workspace 'MoreCombatInfo.vcxproj'))
$entryPath=Join-Path $workspace 'src/more_combat_info/entry.cpp'
$entry=[IO.File]::ReadAllText($entryPath)
$entryBody=$entry.Substring($entry.IndexOf('BOOL WINAPI DllMain'))
if ($entryBody -match 'load|initialize|shutdown|cleanup|inspect|std::|Create') { throw 'Loader entry must remain inert' }
$reader=[IO.File]::ReadAllText((Join-Path $workspace 'src/distance/process_reader.cpp'))
if($reader -match 'OpenProcess|ReadProcessMemory|WriteProcessMemory|VirtualProtect|CreateRemoteThread|CreateToolhelp32Snapshot|MH_' -or $reader -notmatch 'GetModuleHandleW\(nullptr\)' -or $reader -notmatch '__try') {throw 'Distance adapter must remain in-process, bounded and read-only'}
Write-Output ('{0} MCI translation units; bounded read-only distance adapter' -f $active.Count)
. (Join-Path $PSScriptRoot '../tools/build/visual-studio.ps1')
$vcvars=(Get-LabVisualStudio -VisualStudioRoot $VisualStudioRoot).VcVars64
if (!(Test-Path -LiteralPath $vcvars)) { throw 'Existing v145 toolchain missing' }
$objectDir=Join-Path $workspace "obj/Stage2Tests/$Configuration"
$binaryDir=Join-Path $workspace "bin/OfflineTests/$Configuration"
$logDir=Join-Path $workspace 'build-logs'
New-Item -ItemType Directory -Force -Path $objectDir,$binaryDir,$logDir | Out-Null
$runtime=if($Configuration -eq 'Debug'){'/MDd'}else{'/MD'}
$optimization=if($Configuration -eq 'Debug'){'/Od'}else{'/O2'}
$binary=Join-Path $binaryDir 'stage2-ui-host.exe'
$compileLog=Join-Path $logDir "stage2-test-$($Configuration.ToLowerInvariant()).build.log"
$sources=@($active | Where-Object {$_ -notin @('src\more_combat_info\entry.cpp','src\runtime\d3d11_proxy.cpp')})
$compile=@('/nologo','/c','/std:c++17','/EHsc','/W3','/fp:strict','/DUNICODE','/D_UNICODE','/DMORE_COMBAT_INFO_BUILD',$runtime,$optimization,
    ('/I"'+$workspace+'"'),('/I"'+$workspace+'/libs"'),('/Fo"'+$objectDir+'/"'),
    ('"'+$PSScriptRoot+'/stage2_test.cpp"'))
$compile+=@($sources | ForEach-Object {'"'+(Join-Path $workspace $_)+'"'})
$objectNames=@('stage2_test')+@($sources | ForEach-Object {[IO.Path]::GetFileNameWithoutExtension($_)})
$objects=@($objectNames | ForEach-Object {'"'+(Join-Path $objectDir ($_+'.obj'))+'"'})
$link=@('/NOLOGO','/SUBSYSTEM:CONSOLE',('/OUT:"'+$binary+'"'))+$objects+@('kernel32.lib','user32.lib','advapi32.lib','d3d11.lib','dxgi.lib','gdi32.lib','version.lib','bcrypt.lib')
$utf8=[Text.UTF8Encoding]::new($false)
$compileRsp=Join-Path $objectDir 'compile.rsp'; $linkRsp=Join-Path $objectDir 'link.rsp'
[IO.File]::WriteAllLines($compileRsp,$compile,$utf8); [IO.File]::WriteAllLines($linkRsp,$link,$utf8)
$batch=Join-Path $objectDir 'build.cmd'
[IO.File]::WriteAllLines($batch,@('@echo off',('call "'+$vcvars+'" >nul'),
    'if errorlevel 1 exit /b %errorlevel%',('cl.exe @"'+$compileRsp+'" >"'+$compileLog+'" 2>&1'),
    'if errorlevel 1 exit /b %errorlevel%',('link.exe @"'+$linkRsp+'" >>"'+$compileLog+'" 2>&1'),
    'exit /b %errorlevel%'),[Text.Encoding]::ASCII)
& $env:ComSpec /d /c $batch
$code=$LASTEXITCODE
Get-Content -LiteralPath $compileLog
if ($code -ne 0) { throw "Stage 2 test compilation failed ($code)" }
$process=[Diagnostics.Process]::new()
$process.StartInfo.FileName=$binary
$process.StartInfo.WorkingDirectory=$binaryDir
$process.StartInfo.UseShellExecute=$false
$process.StartInfo.CreateNoWindow=$true
$process.StartInfo.RedirectStandardOutput=$true
$process.StartInfo.RedirectStandardError=$true
[void]$process.Start()
$stdout=$process.StandardOutput.ReadToEndAsync(); $stderr=$process.StandardError.ReadToEndAsync()
if (!$process.WaitForExit(45000)) { $process.Kill(); throw 'Stage 2 test timed out' }
[IO.File]::WriteAllText((Join-Path $logDir "stage2-test-$($Configuration.ToLowerInvariant()).run.log"),$stdout.Result)
[IO.File]::WriteAllText((Join-Path $logDir "stage2-test-$($Configuration.ToLowerInvariant()).error.log"),$stderr.Result)
Write-Output $stdout.Result
if ($process.ExitCode -ne 0) { Write-Output $stderr.Result; throw "Stage 2 tests failed ($($process.ExitCode))" }
