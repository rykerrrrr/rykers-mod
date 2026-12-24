# Building Rykers Mod yourself

This is the source of version 0.10.0. You don't need any of this to play: get the download from the releases page.

## What you need

- Windows 10 or 11, x64.
- **Visual Studio 2022** with "Desktop development with C++" and a Windows SDK. Another edition than Community: open its
  "x64 Native Tools Command Prompt" and start the `.bat` files there.
- For the map drawer only: **Rust**, edition 2024 for `x86_64-pc-windows-msvc` (ours was made with 1.100.1) and Git Bash.
- For the app: nothing. It uses the C# compiler that is part of Windows.

## The parts

| Folder | What it makes | How |
|---|---|---|
| `sandbox` | `Sandbox.asi` (the sandbox and its menu), `SandboxInput.dll` (keys and the online guard), `SandboxSaves.dll` (keeps your story saves apart, see [SAVES.md](SAVES.md)) | `sandbox\build.bat` |
| `addon` | `RykersOutfits.asi` (clothes, player models, ragdoll, zombies) | `addon\build.bat` |
| `mapdraw` | `RykersMapDraw.dll` (draws the maps) | `cargo fetch --config net.offline=false` once (it gets the two libraries `Cargo.lock` names), then `bash release.sh` |
| `mounter` | nothing to build: Python scripts that read maps from your own games | see below |
| `app` | the app, in `app\out\public` (Install, Update, Fix, Remove) | `powershell -ExecutionPolicy Bypass -File app\build.ps1` |
| `pack` | the ZIP, and the checks on it | see below |

The two `.bat` files put their files in `build\public` of the same folder. Copy those into your mods folder, beside Kerosene.

`addon\kit` holds the headers of Kerosene and ViceHook with their own licences. The two folders `sandbox` and `addon` need each other: keep them side by side.

## The app's key

The app only installs a pack that is signed. `app\update-key.txt` holds the public half of the key it trusts, as one line: a name, a space, and
the 384 bytes of an RSA 3072 modulus in base64. For a pack of your own, make your own key and give your own file: `app\build.ps1 -KeyFile <file>`.
`app\tools\sign-pack.ps1` signs a pack with the private half. Ours is not in here, of course.

## The map mounter's Python

The download brings a small Python along. `mounter\runtime\make-runtime.py` makes it again from two official downloads: Python 3.13.17 (the
embeddable package from python.org) and NumPy 2.3.4 (the wheel from PyPI). It says what it wants and checks both by their SHA-256.
Put the result in `mounter\python`.

## Checking a download

`verify-release.ps1` at the top of this source checks the ZIP from the releases page: put `SHA256SUMS.txt` and `SHA256SUMS.txt.sig` beside it and run
`powershell -ExecutionPolicy Bypass -File verify-release.ps1 Rykers-Mod-0.10.0-alpha.zip`.

## The pack

`pack\make-public-pack.ps1` puts it together and `pack\check-public-pack.ps1` looks it over. `pack\own-files.txt` lists the SHA-256 of each file
that goes in as it is. Changed a script of the mounter? Run `pack\make-own-files.ps1` again.
`make-public-pack.ps1` takes the folder of this source as `-Root`, `pack\pictures` as `-Pictures`, `pack\packdocs` as `-Docs` and the map drawer as `-Drawer`.
Not in here: the film and photo behind the app (`-Film`), pictures for the menu (without them it shows symbols), and a list with the SHA-256 of our private test files that
the check compares with. So a pack of your own can hold the same programs, but the check will name those as missing.

## Changes

This source is made from our working copy: test code and unfinished parts are left out. Your pull request is still welcome, we carry it over.
