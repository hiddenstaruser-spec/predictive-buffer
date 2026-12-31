# Predictive Input Buffer

Predictive input buffering for **Geometry Dash 2.2091 / Geode 6.2.1**.

The mod simulates a short section of the player's trajectory before allowing an input through. When a delayed press or release is predicted to survive longer, it queues that input for the safer tick. Cube jump presses are explicitly supported. Ship mode is left untouched.

The 2.2091 compatibility update also tracks the active PlayLayer through its hook lifecycle instead of reading the mis-mapped `GameManager::m_playLayer` binding.

## Controls

- **F6** cycles through the buffer stages:
  1. 2 normal / 2 wave ticks
  2. 4 / 4 ticks
  3. 8 / 8 ticks
  4. 16 / 8 ticks
  5. 32 / 16 ticks
  6. 64 / 32 ticks
  7. 120 / 60 ticks
  8. Custom values from the Geode settings sliders (0–240 ticks each)
  9. Off
- **Geode settings** includes a master enable switch, a cube-input toggle, and custom cube/ground and wave tick sliders.

The Windows console logs each level change, every F6 stage change, settings changes, and inputs that were successfully delayed. Buffering is active in playable online/downloaded levels. The Created tab and editor playtests are excluded.

## Build

Use the Geode SDK for v6 and a Windows C++ toolchain, then run `geode build` from this project directory. The target is Geometry Dash 2.2091 on Windows x64.

Original project: https://github.com/fraudian/Predictive-Input-Buffer
