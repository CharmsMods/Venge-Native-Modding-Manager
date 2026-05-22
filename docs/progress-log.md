# Progress Log

## Current implementation
- Added a Python catalog generator that merges website and updated asset sources into `runtime/data/catalog.json`
- Normalized base assets into `runtime/assets/base/files/assets/{folder}/1/{filename}`
- Created a portable C++ desktop app with Dear ImGui, GLFW, and OpenGL3
- Implemented shared in-memory app state, mod library loading, active profile persistence, direct file replacement, preview/apply deployment, and full clean/reset
- Added Explorer-friendly `build.bat` that stops the running app, ensures Python generator dependencies, configures CMake, and builds the executable

## Known limitations
- The v1 UI is text-first and does not render thumbnails or waveform/audio previews
- CSS, user scripts, browser export, and non-`png/jpg/mp3` assets are intentionally deferred
- Import warnings can be noisy when a source folder contains many future-phase file types
