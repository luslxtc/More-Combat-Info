# Read the explicit MCI source list for the tests that build against it.
function Get-LabProjectSources([string]$ProjectPath) {
    $projectPath=[IO.Path]::GetFullPath($ProjectPath)
    [xml]$project=Get-Content -LiteralPath $projectPath -Raw
    $sharedPath=Join-Path (Split-Path -Parent $projectPath) 'tools/build/shared-hud.props'
    if(!@($project.Project.Import | Where-Object {$_.Project -eq 'tools\build\shared-hud.props'}).Count){throw 'Shared build list not imported'}
    [xml]$shared=Get-Content -LiteralPath $sharedPath -Raw
    @($project.Project.ItemGroup.ClCompile)+@($shared.Project.ItemGroup.ClCompile) |
        Where-Object {$_.Include -and $_.ExcludedFromBuild -ne 'true'} |
        ForEach-Object {$_.Include}
}
