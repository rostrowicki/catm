# Installing catm on Windows (PowerShell)

`catm.exe` is a single, statically linked x64 binary. No installer, runtime or redistributable is needed.

## Option A - Use the release package

1. Download `catm-0.1.0-win-x64.zip` from the [Releases page](https://github.com/rostrowicki/catm/releases) (or build it, see below).
2. Extract it to a permanent folder and add that folder to your user `PATH`:

```powershell
$dir = "$env:LOCALAPPDATA\Programs\catm"
New-Item -ItemType Directory -Force $dir | Out-Null
Expand-Archive -Force .\catm-0.1.0-win-x64.zip $dir

$userPath = [Environment]::GetEnvironmentVariable('Path', 'User')
if (($userPath -split ';') -notcontains $dir) {
    [Environment]::SetEnvironmentVariable('Path', "$userPath;$dir", 'User')
}
$env:Path += ";$dir"   # current session
```

3. Verify (open a new terminal for other sessions):

```powershell
catm --version
catm .\README.md
```

If a downloaded zip is blocked by SmartScreen, run `Unblock-File .\catm-0.1.0-win-x64.zip` before extracting.

## Option B - Build from source

Requires Visual Studio (C++ workload) or Build Tools, CMake and Ninja. Run from a *Developer PowerShell for VS*:

```powershell
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
cmake --build build-release
ctest --test-dir build-release --output-on-failure
```

The binary is `build-release\catm.exe`. Copy it to the install folder from Option A.
Always pass `-DCMAKE_BUILD_TYPE=Release`; otherwise a larger debug binary may be produced.

## Using catm as the default Markdown viewer

`cat` is already an alias of `Get-Content` in PowerShell, so add a function to your profile (`notepad $PROFILE`):

```powershell
function catmd { catm @args }   # explicit command
# Optional: render .md files with catm, everything else with Get-Content.
# Aliases outrank functions in PowerShell, so remove the built-in alias first.
Remove-Item Alias:cat -Force -ErrorAction SilentlyContinue
function cat {
    if ($args.Count -gt 0 -and $args[0] -is [string] -and $args[0] -like '*.md') { catm @args }
    else { Get-Content @args }
}
```

Piping works too, and color is suppressed automatically when output is redirected:

```powershell
Get-Content notes.md | catm
catm notes.md | more
catm --color always notes.md | less -R   # force color through a pager
```

fzf preview:

```powershell
rg --files -g '*.md' | fzf --preview 'catm --color always {}'
```

## Terminal requirements

- Windows Terminal, or any console with ANSI/VT support (catm enables VT mode itself on Windows 10+).
- A font with box-drawing glyphs; use `--icons ascii` if emoji or icons render poorly.
- `NO_COLOR=1` or `--no-color` disables styling.

## Upgrade and uninstall

- Upgrade: overwrite `catm.exe` in the install folder.
- Uninstall: delete the folder and remove it from the user `PATH`:

```powershell
$dir = "$env:LOCALAPPDATA\Programs\catm"
$p = ([Environment]::GetEnvironmentVariable('Path', 'User') -split ';' | Where-Object { $_ -ne $dir }) -join ';'
[Environment]::SetEnvironmentVariable('Path', $p, 'User')
Remove-Item -Recurse -Force $dir
```

## Troubleshooting

| Symptom | Fix |
|---|---|
| `catm` is not recognized | Open a new terminal; check `$env:Path -split ';'` contains the install folder |
| Garbled `←[0m` sequences | Use Windows Terminal or enable VT; or pass `--no-color` |
| Wrong width in pipes | Pass `--width <n>` |
