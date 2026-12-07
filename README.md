# More Combat Info

A read-only combat HUD for Fallout 76 (Steam `1.7.28.11`), built with AI agents. Active while a VATS target is selected, it displays the additive, weak-point, and multiplicative terms behind attack estimates.

## Technical notes and limits

Implemented as a `d3d11.dll` proxy, the mod reads combat parameters via bounded process memory reads and observes frame presentation by temporarily replacing COM vtable pointers on DXGI swap-chain and factory objects (forwarding all calls and restoring pointers when stopped). It uses no separate injector, patches no code, writes no game state, calls no internal functions, and makes no network connections.

Despite its read-only design, a `d3d11.dll` proxy replacing DXGI vtables looks no safer to integrity checks than any other third-party DLL. Provided as-is for build `1.7.28.11` with no safety or update guarantees. See `player-damage-guide.md` in the repository root for the underlying damage math research.

## Build and test

No precompiled binaries are distributed; build from source using Visual Studio 18 (v145 C++ x64 toolset) and the Windows SDK via `MoreCombatInfo.sln` or:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Target MoreCombatInfo -Channel Steam -Configuration Release
```

Place the compiled `d3d11.dll` alongside `Fallout76.exe`. Offline verification scripts:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/run-project-layout.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/run-stage2.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/run-more-combat-info-ui.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/run-more-combat-info.ps1 -Configuration Release
```

## License

Project source is licensed under the MIT License (`LICENSE`). Third-party components are listed in `licenses/ImGui-and-fonts.txt`.
