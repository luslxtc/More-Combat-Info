param(
    [ValidateSet('MoreCombatInfo')][string]$Target='MoreCombatInfo',
    [ValidateSet('Steam')][string]$Channel='Steam',
    [ValidateSet('Debug','Release')][string]$Configuration='Release',
    [string]$VisualStudioRoot,
    [ValidateSet('1.7.28.11')][string]$MciGameVersion='1.7.28.11'
)
$ErrorActionPreference='Stop'

# MSBuild's CL task copies the process environment into a case-insensitive
# dictionary; duplicate case variants such as no_proxy/NO_PROXY abort the
# compiler with MSB6001 before it starts. Remove the duplicates first so a
# proxy-configured shell can still build.
if (-not ('MciBuildEnvironment' -as [type])) {
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

public static class MciBuildEnvironment
{
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern IntPtr GetEnvironmentStringsW();
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool FreeEnvironmentStringsW(IntPtr block);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern bool SetEnvironmentVariableW(string name, string value);

    public static int RemoveCaseDuplicates()
    {
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var duplicates = new List<string>();
        IntPtr block = GetEnvironmentStringsW();
        IntPtr p = block;
        while (true)
        {
            string entry = Marshal.PtrToStringUni(p);
            if (entry == null || entry.Length == 0) break;
            p = (IntPtr)((long)p + (entry.Length + 1) * 2);
            int eq = entry.IndexOf('=');
            if (eq <= 0) continue;
            string name = entry.Substring(0, eq);
            if (!seen.Add(name)) duplicates.Add(name);
        }
        FreeEnvironmentStringsW(block);
        int removed = 0;
        foreach (string name in duplicates)
        {
            if (SetEnvironmentVariableW(name, null)) removed++;
        }
        return removed;
    }
}
'@
}
$removed=[MciBuildEnvironment]::RemoveCaseDuplicates()
if($removed -gt 0){Write-Output ('Removed {0} case-duplicate environment entries.' -f $removed)}

$root=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
. (Join-Path $PSScriptRoot 'build/visual-studio.ps1')
$msbuild=(Get-LabVisualStudio -VisualStudioRoot $VisualStudioRoot).MSBuild
$project=$Target+'.vcxproj'
$logDirectory=Join-Path $root 'build-logs/build';[void][IO.Directory]::CreateDirectory($logDirectory)
$logTarget=$Target+'-'+$Channel
$log=Join-Path $logDirectory ($logTarget+'-'+$Configuration+'.log')
$arguments=@((Join-Path $root $project),'/t:Build',('/p:Configuration='+$Configuration),'/p:Platform=x64',('/p:MciGameVersion='+$MciGameVersion),
    '/p:TrackFileAccess=false','/p:ForceRebuild=true','/m:2','/nologo','/verbosity:minimal','/fl',('/flp:logfile='+$log))
& $msbuild @arguments
if($LASTEXITCODE -ne 0){throw ('Build failed; see '+$log)}
