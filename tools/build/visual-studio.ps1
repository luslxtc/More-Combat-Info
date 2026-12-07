function Get-LabVisualStudio {
    param([string]$VisualStudioRoot)

    if ($VisualStudioRoot) {
        $installations = @((Resolve-Path -LiteralPath $VisualStudioRoot -ErrorAction Stop).ProviderPath)
    } else {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
        if (!(Test-Path -LiteralPath $vswhere -PathType Leaf)) {
            $command = Get-Command vswhere.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
            if (!$command) { throw 'vswhere.exe not found. Install Visual Studio 18 with C++ x64 tools or pass -VisualStudioRoot.' }
            $vswhere = $command.Source
        }
        $installations = @(& $vswhere -products '*' -version '[18,19)' -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath)
        if ($LASTEXITCODE -ne 0) { throw "vswhere.exe failed ($LASTEXITCODE)." }
    }

    foreach ($installation in $installations) {
        $versionFile = Join-Path $installation 'VC/Auxiliary/Build/Microsoft.VCToolsVersion.v145.default.txt'
        if (!(Test-Path -LiteralPath $versionFile -PathType Leaf)) { continue }
        $version = [IO.File]::ReadAllText($versionFile).Trim()
        if ($version -notmatch '^14\.\d+\.\d+(\.\d+)?$') { continue }

        $msbuild = Join-Path $installation 'MSBuild/Current/Bin/MSBuild.exe'
        $vcvars = Join-Path $installation 'VC/Auxiliary/Build/vcvars64.bat'
        $compilerBin = Join-Path $installation "VC/Tools/MSVC/$version/bin/Hostx64/x64"
        $dumpbin = Join-Path $compilerBin 'dumpbin.exe'
        $compiler = Join-Path $compilerBin 'cl.exe'
        $missing = @($msbuild, $vcvars, $dumpbin, $compiler | Where-Object { !(Test-Path -LiteralPath $_ -PathType Leaf) })
        if ($missing.Count) { continue }

        return [pscustomobject]@{
            Root = $installation
            MSBuild = $msbuild
            VcVars64 = $vcvars
            Dumpbin = $dumpbin
        }
    }

    $location = if ($VisualStudioRoot) { " at $VisualStudioRoot" } else { '' }
    throw "Visual Studio 18 with the v145 x64 C++ tools and MSBuild was not found$location."
}
