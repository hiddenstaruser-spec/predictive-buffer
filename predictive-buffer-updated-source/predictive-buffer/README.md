# Predictive Input Buffer — GD 2.2091 / Geode 6.0.0

This source update adds:

- Buffering in online and local PlayLayer levels (not just the Created tab).
- Explicit cube jump buffering, with an in-game toggle.
- Geode settings for master enable, cube buffering, and custom tick limits.
- Two tick sliders (cube/ground and wave), each ranging from 0 to 240. They are used by F6 Stage 8 (CUSTOM).
- Expanded F6 stages and terminal logging for level changes, stage changes, setting changes, and saved inputs.

## Build

This project targets **Geometry Dash 2.2091** and **Geode 6.0.0**. On Windows, install the matching Geode SDK/CLI and a C++ build toolchain, then run:

```powershell
geode build
```

The build creates the `.geode` package. Do not install a previously generated package from `dist/` as an updated build; the old binary is intentionally not included in this source-only update.
