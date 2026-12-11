# GD Toolkit — v0.1.0 starter

A Windows-only Geode mod project targeting Geometry Dash **2.2081**.

## Build with GitHub Actions

1. Create a new GitHub repository.
2. Upload the contents of this folder to the repository root.
3. Open the **Actions** tab.
4. Select **Build GD Toolkit (Windows)**.
5. Click **Run workflow** (or push a commit to trigger a build).
6. Open the completed run and download the `GD-Toolkit-Windows` artifact.
7. The artifact contains the `.geode` package.

No local C++ compiler or Geode SDK installation is needed for this workflow.

## Current status

This is the initial buildable project foundation. It currently:
- Declares Windows GD 2.2081 as its target.
- Pins the Geode SDK to v5.11.2.
- Builds only the Win64 target in GitHub Actions.
- Logs a message when the mod loads.

The Mega Hack-style interface and actual gameplay/visual features are the next development milestones. They are deliberately not represented as finished when they have not yet been implemented.

## Project layout

- `mod.json` — Geode metadata and compatibility target.
- `CMakeLists.txt` — CMake project and Geode SDK setup.
- `src/main.cpp` — mod entry point.
- `.github/workflows/build.yml` — Windows GitHub Actions build.
