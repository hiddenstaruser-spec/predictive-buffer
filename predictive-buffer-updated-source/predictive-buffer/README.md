# Predictive Input Buffer — GD 2.2091 / Geode 6.0.0

This project targets **Geometry Dash 2.2091** and **Geode 6.0.0**.

## Features

- Predictive input buffering in playable online/downloaded levels.
- The Created tab / editor playtest context is excluded.
- Explicit cube jump buffering, with an in-game toggle.
- Geode settings for master enable, cube buffering, and custom tick limits.
- Two tick sliders (cube/ground and wave), each ranging from 0 to 240. They are used by F6 Stage 8 (CUSTOM).
- Nine F6 stages, ending with CUSTOM and OFF.
- Windows console logging for level changes, F6 stage changes, setting changes, and inputs that were successfully delayed.

## Build

A GitHub Actions workflow builds the Windows x64 `.geode` package automatically when the project changes, and can also be run manually from the Actions tab.

The build uses the Geode v6 SDK declared in `mod.json` and the official `geode-sdk/build-geode-mod` action.
