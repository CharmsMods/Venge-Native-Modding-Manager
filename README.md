# Venge Mod Manager

Windows desktop modding tool for the Venge client, built with C++, Dear ImGui, and CMake.

## What stays in git

This repository keeps:

- application source in `src/`
- build/catalog tooling in `tools/`
- docs in `docs/`
- website download page in `website/`
- required asset-source inputs currently used by the build:
  - `WEBSITE CODE/`
  - `Updated Assets/`
  - `in game pictures/`

This repository does **not** keep generated output:

- `build/`
- `runtime/`
- local ImGui/editor state
- compiled binaries and intermediate files

## Local development

Build the app with:

```bat
build.bat
```

That script:

1. stops the running app if needed
2. configures CMake
3. builds the Release executable
4. copies runtime data next to the EXE

## Working with Codex

The smoothest workflow is:

1. Keep this folder as your main working repo.
2. Ask Codex to make changes directly in the repo.
3. Build locally with `build.bat`.
4. Test the EXE.
5. Review `git status`.
6. Commit when a chunk of work is actually solid.
7. Push to GitHub only source/build-input changes, not generated output.

## GitHub flow

Recommended repo layout:

- default branch: `main`
- ordinary source changes: normal commits/pushes
- downloadable EXE: GitHub Releases only

## Release flow

When you decide a build is worth shipping:

1. Build the EXE locally.
2. Create a GitHub Release.
3. Upload `VengeModManager.exe` to that release.
4. Paste the release asset URL into `website/config.js`.
5. Push that small website config update.

That keeps the repo history clean while letting the website always point at the latest public EXE.

## Current note

The website is already prepared for a future GitHub Release download URL, but no release is linked yet on purpose.
