// Predictive Input Buffer - GD 2.2091 / Geode 6.0.0.
// Updated with configurable cube buffering, custom tick sliders, and F6 stage logging.
//
// Port notes:
//  - PlayLayer::init uses the 2.2091 signature.
//  - flipGravity is hooked on GJBaseGameLayer in 2.2091.
//  - Buffering is disabled in the Created tab (GJLevelType::Editor).
//  - Stage and level changes are written to the Windows console.

#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Windows.h>
#include <cstdio>
#include <algorithm>
#include <vector>

using namespace geode::prelude;

// ============================================================================
//  USER SETTINGS
// ============================================================================

// True Wave Spam Guard: only bypasses the buffer if you do at least
// SPAM_STREAK_REQUIRED consecutive inputs faster than SPAM_INTERVAL_TICKS apart.
// This keeps isolated micro-clicks and spike/sawblade dodges 100% protected!
constexpr int SPAM_INTERVAL_TICKS = 8;
constexpr int SPAM_STREAK_REQUIRED = 3;

// ============================================================================

// True only while a non-editor PlayLayer is active. Created-tab playtests are excluded.
static bool s_active = false;
// Track the active layer directly; s_playLayer reads a mis-mapped field in GD 2.2091 bindings.
static PlayLayer* s_playLayer = nullptr;

class TrajectoryBufferSim {
private:
    PlayerObject* m_simPlayer1 = nullptr;
    PlayerObject* m_simPlayer2 = nullptr;

    bool m_simulating = false;
    bool m_firingBuffered = false;
    bool m_simulationDead = false;

    // Tracks actual physical mouse state vs what PlayLayer currently has active
    bool m_physicalHolding = false;
    bool m_gameHolding = false;

    // F6 stages: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 32/16 ->
    // 64/32 -> 120/60 -> CUSTOM -> OFF (normal/cube, wave).
    int  m_presetIndex = 0;
    bool m_enabled = true;
    bool m_bufferEnabled = true;
    bool m_bufferCubeInputs = true;
    int  m_maxTicksNormal = 2;
    int  m_maxTicksWave = 2;
    int  m_customCubeTicks = 2;
    int  m_customWaveTicks = 2;

    // Buffer state
    int  m_waitTicks = -1;          // -1 = inactive, >= 0 = countdown ticks, -2 = queued opposite tick
    bool m_bufferedPush = true;     // true = buffered PRESS, false = buffered RELEASE
    bool m_queuedOpposite = false;  // true if user quickly released/re-pressed during wait
    float m_frameDt = 0.25f;        // GD 240 TPS normalized dt is 0.25f

    // Streak-based Spam Guard state
    int  m_ticksSinceLastInput = 999;
    int  m_rapidInputStreak = 0;

    PlayerObject* createTrajectoryPlayer() {
        PlayLayer* pl = s_playLayer;
        if (!pl) return nullptr;

        PlayerObject* player = PlayerObject::create(1, 1, pl, pl, true);
        player->retain();
        player->setPosition({0, 105});
        player->setVisible(false);
        pl->m_objectLayer->addChild(player);
        return player;
    }

    void resetCollisionLog(PlayerObject* self) {
        self->m_collisionLogTop->removeAllObjects();
        self->m_collisionLogBottom->removeAllObjects();
        self->m_collisionLogLeft->removeAllObjects();
        self->m_collisionLogRight->removeAllObjects();
    }

    // Matches Show Trajectory's exact attribute + hitbox size synchronization
    void syncSimPlayer(PlayerObject* sim, PlayerObject* real) {
        sim->setVisible(false);
        sim->copyAttributes(real);
        sim->setScale(real->getScale());
        sim->setContentSize(real->getContentSize());
        sim->m_width = real->m_width;
        sim->m_height = real->m_height;
        sim->m_gravityMod = real->m_gravityMod;
        sim->m_isOnGround = real->m_isOnGround;
        sim->m_isUpsideDown = real->m_isUpsideDown;
        sim->m_vehicleSize = real->m_vehicleSize;
        sim->m_playerSpeed = real->m_playerSpeed;
    }

    float getValidDt() const {
        if (m_frameDt > 0.001f && m_frameDt < 2.0f) {
            return m_frameDt;
        }
        return 0.25f;
    }

public:
    void init() {
        PlayLayer* pl = s_playLayer;
        if (!pl) return;

        m_simPlayer1 = createTrajectoryPlayer();
        m_simPlayer2 = createTrajectoryPlayer();
        m_waitTicks = -1;
        m_queuedOpposite = false;
        m_physicalHolding = false;
        m_gameHolding = false;
        m_simulating = false;
        m_firingBuffered = false;
        m_ticksSinceLastInput = 999;
        m_rapidInputStreak = 0;
    }

    void quit() {
        if (m_simPlayer1) {
            m_simPlayer1->release();
            m_simPlayer1 = nullptr;
        }
        if (m_simPlayer2) {
            m_simPlayer2->release();
            m_simPlayer2 = nullptr;
        }
        m_simulating = false;
        m_firingBuffered = false;
        m_waitTicks = -1;
        m_queuedOpposite = false;
        m_rapidInputStreak = 0;
    }

    void configureSettings() {
        auto mod = Mod::get();
        m_bufferEnabled = mod->getSettingValue<bool>("buffer-enabled");
        m_bufferCubeInputs = mod->getSettingValue<bool>("buffer-cube-inputs");
        m_customCubeTicks = static_cast<int>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("cube-buffer-ticks"), 0, 240));
        m_customWaveTicks = static_cast<int>(std::clamp<int64_t>(
            mod->getSettingValue<int64_t>("wave-buffer-ticks"), 0, 240));
    }

    void setBufferEnabled(bool value) {
        m_bufferEnabled = value;
        if (!value) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
        }
        printf("[InputBuffer] Setting: Input Buffer %s\n", value ? "ENABLED" : "DISABLED");
        fflush(stdout);
    }

    void setCubeBufferEnabled(bool value) {
        m_bufferCubeInputs = value;
        if (!value) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
        }
        printf("[InputBuffer] Setting: Cube input buffering %s\n", value ? "ENABLED" : "DISABLED");
        fflush(stdout);
    }

    void setCustomCubeTicks(int64_t value) {
        m_customCubeTicks = static_cast<int>(std::clamp<int64_t>(value, 0, 240));
        if (m_presetIndex == 7) m_maxTicksNormal = m_customCubeTicks;
        printf("[InputBuffer] Setting: Custom cube/ground buffer = %d / 240 ticks\n", m_customCubeTicks);
        if (m_presetIndex == 7) printStage("ACTIVE STAGE UPDATE ->");
        fflush(stdout);
    }

    void setCustomWaveTicks(int64_t value) {
        m_customWaveTicks = static_cast<int>(std::clamp<int64_t>(value, 0, 240));
        if (m_presetIndex == 7) m_maxTicksWave = m_customWaveTicks;
        printf("[InputBuffer] Setting: Custom wave buffer = %d / 240 ticks\n", m_customWaveTicks);
        if (m_presetIndex == 7) printStage("ACTIVE STAGE UPDATE ->");
        fflush(stdout);
    }

    int getActiveCubeTicks() const {
        return std::clamp(m_maxTicksNormal, 0, 240);
    }

    int getActiveWaveTicks() const {
        return std::clamp(m_maxTicksWave, 0, 240);
    }

    void printStage(const char* prefix) const {
        if (m_presetIndex == 7) {
            printf("[InputBuffer] %s STAGE 8/9: CUSTOM | Cube/Ground: %d / 240 ticks | Wave: %d / 240 ticks%s\n",
                prefix, m_customCubeTicks, m_customWaveTicks,
                m_bufferEnabled ? "" : " | MASTER DISABLED");
        } else if (m_presetIndex == 8 || !m_enabled) {
            printf("[InputBuffer] %s STAGE 9/9: OFF | 0 ticks | Raw input%s\n",
                prefix, m_bufferEnabled ? "" : " | MASTER DISABLED");
        } else {
            printf("[InputBuffer] %s STAGE %d/9 | Cube/Ground: %d ticks | Wave: %d ticks%s\n",
                prefix, m_presetIndex + 1, getActiveCubeTicks(), getActiveWaveTicks(),
                m_bufferEnabled ? "" : " | MASTER DISABLED");
        }
        fflush(stdout);
    }

    // Stage 8 is user-configurable through the Geode settings sliders (0-240 ticks).
    void cyclePreset() {
        m_presetIndex = (m_presetIndex + 1) % 9;
        m_waitTicks = -1;
        m_queuedOpposite = false;

        switch (m_presetIndex) {
            case 0: m_enabled = true; m_maxTicksNormal = 2;   m_maxTicksWave = 2;  break;
            case 1: m_enabled = true; m_maxTicksNormal = 4;   m_maxTicksWave = 4;  break;
            case 2: m_enabled = true; m_maxTicksNormal = 8;   m_maxTicksWave = 8;  break;
            case 3: m_enabled = true; m_maxTicksNormal = 16;  m_maxTicksWave = 8;  break;
            case 4: m_enabled = true; m_maxTicksNormal = 32;  m_maxTicksWave = 16; break;
            case 5: m_enabled = true; m_maxTicksNormal = 64;  m_maxTicksWave = 32; break;
            case 6: m_enabled = true; m_maxTicksNormal = 120; m_maxTicksWave = 60; break;
            case 7:
                m_enabled = true;
                m_maxTicksNormal = m_customCubeTicks;
                m_maxTicksWave = m_customWaveTicks;
                break;
            case 8:
                m_enabled = false;
                m_maxTicksNormal = 0;
                m_maxTicksWave = 0;
                break;
        }

        printStage("F6 STAGE CHANGE ->");
    }

    void logLevelChanged(GJGameLevel* level) const {
        const char* levelName = level ? level->m_levelName.c_str() : "(unknown level)";
        printf("\n[InputBuffer] LEVEL CHANGE: %s\n", levelName);
        printStage("CURRENT");
    }

    bool isSimulating() const { return m_simulating; }
    bool isFiringBuffered() const { return m_firingBuffered; }
    bool isCubeBufferEnabled() const { return m_bufferCubeInputs; }

    bool checkSimulationDeath(PlayerObject* player) {
        if (m_simulating && (player == m_simPlayer1 || player == m_simPlayer2)) {
            m_simulationDead = true;
            return true;
        }
        // Real player died -> clear any pending buffer so respawn is 100% clean
        m_waitTicks = -1;
        m_queuedOpposite = false;
        m_gameHolding = false;
        m_rapidInputStreak = 0;
        return false;
    }

    void setFrameDelta(float dt) {
        PlayLayer* pl = s_playLayer;
        if (pl && pl->m_gameState.m_timeWarp > 0.f) {
            m_frameDt = dt / pl->m_gameState.m_timeWarp;
        } else {
            m_frameDt = dt;
        }
    }

    int getSurvivalTicks(PlayLayer* pl, PlayerObject* realP1, PlayerObject* realP2, bool isDual, int delayFrames, bool actionPush, int maxTicks) {
        if (!pl || !m_simPlayer1 || !realP1) return maxTicks;

        m_simulating = true;
        m_simulationDead = false;

        syncSimPlayer(m_simPlayer1, realP1);
        if (isDual && m_simPlayer2 && realP2) {
            syncSimPlayer(m_simPlayer2, realP2);
        }

        // Before delayFrames, maintain the pre-input button state
        if (delayFrames > 0) {
            if (!actionPush) {
                m_simPlayer1->pushButton(PlayerButton::Jump);
                if (isDual && m_simPlayer2) {
                    m_simPlayer2->pushButton(PlayerButton::Jump);
                }
            } else {
                m_simPlayer1->releaseButton(PlayerButton::Jump);
                if (isDual && m_simPlayer2) {
                    m_simPlayer2->releaseButton(PlayerButton::Jump);
                }
            }
        }

        float dt = getValidDt();
        int survived = 0;
        bool isContinuousMode = realP1->m_isDart || realP1->m_isBird || realP1->m_isSwing ||
                                (isDual && realP2 && (realP2->m_isDart || realP2->m_isBird || realP2->m_isSwing));
        int airborneTicks = 0;
        int safeLandedTicks = 0;

        for (int i = 0; i < delayFrames + maxTicks; i++) {
            if (i == delayFrames) {
                if (actionPush) {
                    m_simPlayer1->pushButton(PlayerButton::Jump);
                    if (isDual && m_simPlayer2) {
                        m_simPlayer2->pushButton(PlayerButton::Jump);
                    }
                } else {
                    m_simPlayer1->releaseButton(PlayerButton::Jump);
                    if (isDual && m_simPlayer2) {
                        m_simPlayer2->releaseButton(PlayerButton::Jump);
                    }
                }
            }

            m_simPlayer1->update(dt);
            m_simPlayer1->updateRotation(dt);
            if (isDual && m_simPlayer2) {
                m_simPlayer2->update(dt);
                m_simPlayer2->updateRotation(dt);
            }
            if (m_simulationDead) break;

            resetCollisionLog(m_simPlayer1);
            pl->checkCollisions(m_simPlayer1, dt, false);
            if (m_simulationDead) break;

            if (isDual && m_simPlayer2 && realP2) {
                resetCollisionLog(m_simPlayer2);
                pl->checkCollisions(m_simPlayer2, dt, false);
                if (m_simulationDead) break;
            }

            if (i >= delayFrames) {
                survived++;
                if (!isContinuousMode) {
                    bool p1Grounded = m_simPlayer1->m_isOnGround;
                    bool p2Grounded = (!isDual || !m_simPlayer2) ? true : m_simPlayer2->m_isOnGround;
                    if (!p1Grounded || !p2Grounded) {
                        airborneTicks++;
                        safeLandedTicks = 0;
                    } else if (airborneTicks >= 15) {
                        safeLandedTicks++;
                        if (safeLandedTicks >= 10) {
                            survived = maxTicks;
                            break;
                        }
                    }
                }
            }
        }

        m_simulating = false;
        return survived;
    }

    bool isCubeMode(PlayerObject* player) const {
        return player &&
            !player->m_isShip && !player->m_isBird && !player->m_isBall &&
            !player->m_isDart && !player->m_isRobot && !player->m_isSpider &&
            !player->m_isSwing;
    }

    bool interceptInput(GJBaseGameLayer* layer, bool push, bool isPlayer1) {
        PlayLayer* pl = s_playLayer;
        if (!pl) return true;

        bool isDual = pl->m_gameState.m_isDualMode && pl->m_player2 != nullptr;
        bool isTwoPlayerControl = pl->m_level && pl->m_level->m_twoPlayerMode;

        // Keep Player 2 synced with Player 1 in 1-player Dual mode
        if (!isPlayer1) {
            if (isDual && !isTwoPlayerControl && (m_waitTicks >= 0 || m_waitTicks == -2)) {
                return false;
            }
            return true;
        }

        // Always record the user's true physical mouse/key state first!
        m_physicalHolding = push;

        if (!m_enabled || !m_bufferEnabled) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
            m_gameHolding = push;
            return true;
        }

        PlayerObject* p1 = layer->m_player1;
        PlayerObject* p2 = isDual ? pl->m_player2 : nullptr;
        if (!p1 || p1->m_isDead) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
            m_gameHolding = push;
            return true;
        }

        // 1. NEVER touch Ship mode (or Dual with Ship)
        if (p1->m_isShip || (isDual && p2 && p2->m_isShip)) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
            m_gameHolding = push;
            return true;
        }

        // 2. If an input is currently waiting in the buffer and the user quickly releases
        // (or re-presses) 1-2 ticks later, queue it for the next tick so fast taps are never eaten
        if (m_waitTicks >= 0) {
            if (push != m_bufferedPush) {
                m_queuedOpposite = true;
            } else {
                m_queuedOpposite = false;
            }
            m_ticksSinceLastInput = 0;
            return false;
        }

        // If a queued opposite action is due to fire on the next tick (m_waitTicks == -2)
        // and the user clicks again, fire the pending opposite action first
        if (m_waitTicks == -2) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
            if (m_gameHolding != !m_bufferedPush) {
                m_SimFireButton(pl, !m_bufferedPush);
            }
        }

        bool isWave = p1->m_isDart || (isDual && p2 && p2->m_isDart);
        bool isCube = isCubeMode(p1) || (isDual && isCubeMode(p2));
        bool isMiniWave = (p1->m_isDart && p1->m_vehicleSize < 1.0f) ||
                          (isDual && p2 && p2->m_isDart && p2->m_vehicleSize < 1.0f);

        // Cube jump presses are explicitly supported. This toggle only bypasses cube-mode
        // inputs; other non-wave modes continue using the regular stage limits.
        if (isCube && !m_bufferCubeInputs) {
            m_gameHolding = push;
            return true;
        }

        // 3. STREAK-BASED WAVE SPAM GUARD:
        // Only bypasses if you perform 3+ rapid inputs in a row (< 8 ticks apart).
        // Single micro-clicks and normal Wave turns around spikes/sawblades stay 100% active!
        if (m_ticksSinceLastInput < SPAM_INTERVAL_TICKS) {
            m_rapidInputStreak++;
        } else {
            m_rapidInputStreak = 0;
        }
        m_ticksSinceLastInput = 0;

        if (isWave && m_rapidInputStreak >= SPAM_STREAK_REQUIRED) {
            m_gameHolding = push;
            return true;
        }

        // Only Wave (m_isDart) and Robot (m_isRobot) change trajectory on RELEASE
        bool releaseAffectsPhysics = p1->m_isDart || p1->m_isRobot ||
                                     (isDual && p2 && (p2->m_isDart || p2->m_isRobot));
        if (!push && !releaseAffectsPhysics) {
            m_gameHolding = false;
            return true;
        }

        m_queuedOpposite = false;
        const char* act = push ? "PRESS" : "RELEASE";

        // Full Show-Trajectory lookahead for Wave (65 ticks / 50 ticks Mini Wave)
        // so it sees spikes and sawblades 1-3 blocks ahead along the diagonal path!
        int targetHorizon = isMiniWave ? 50 : (isWave ? 65 : 160);
        int maxDelayFrames = isWave ? m_maxTicksWave : m_maxTicksNormal;

        // 4. Check Frame 0 (immediate input) across the full trajectory horizon
        int ticksFrame0 = getSurvivalTicks(pl, p1, p2, isDual, 0, push, targetHorizon);
        if (ticksFrame0 >= targetHorizon) {
            m_gameHolding = push;
            return true;
        }

        // 5. Frame 0 hits a spike, sawblade, or slope within the horizon!
        // Scan +1..maxDelayFrames for the earliest delay that genuinely clears the obstacle.
        int bestDelay = 0;
        int bestTicks = ticksFrame0;

        for (int delay = 1; delay <= maxDelayFrames; delay++) {
            int ticks = getSurvivalTicks(pl, p1, p2, isDual, delay, push, targetHorizon);

            if (isWave) {
                // In Wave mode, delaying a turn inside a flat corridor naturally adds ~(2 * delay)
                // ticks against the opposite wall. Require at least (2 * delay + 10) extra ticks
                // so we ONLY buffer when the delayed trajectory actually clears past a spike,
                // sawblade, or corner!
                int minClearedGain = (delay * 2) + 10;
                if (ticks >= targetHorizon && (ticks - ticksFrame0) >= (delay * 2) + 6) {
                    bestDelay = delay;
                    bestTicks = ticks;
                    break;
                }
                if (ticks >= ticksFrame0 + minClearedGain && ticks > bestTicks + 2) {
                    bestDelay = delay;
                    bestTicks = ticks;
                    if (ticks >= targetHorizon) break;
                }
            } else {
                if (ticks >= targetHorizon) {
                    bestDelay = delay;
                    bestTicks = ticks;
                    break;
                }
                if (ticks > bestTicks + 12) {
                    bestDelay = delay;
                    bestTicks = ticks;
                }
            }
        }

        if (bestDelay > 0) {
            const char* modeName = isWave ? "WAVE" : (isCube ? "CUBE" : "GROUND/OTHER");
            printf("[InputBuffer] *** %s SAVED +%d TICKS (%.2f frames @ 60fps) %s! (Frame0: %d -> Delayed: %d) [Limit: %d/240] ***\n",
                modeName, bestDelay, bestDelay / 4.0f, act, ticksFrame0, bestTicks, maxDelayFrames);
            fflush(stdout);
            m_bufferedPush = push;
            m_waitTicks = bestDelay;
            return false;
        }

        m_gameHolding = push;
        return true;
    }

    void onPlayerUpdate(PlayerObject* player) {
        PlayLayer* pl = s_playLayer;
        if (!pl || player != pl->m_player1) return;

        // Check F6 before m_enabled check so you can always cycle back ON when it is OFF!
        if (GetAsyncKeyState(VK_F6) & 1) {
            cyclePreset();
        }

        if (!m_enabled || !m_bufferEnabled) {
            if (m_waitTicks != -1) {
                m_waitTicks = -1;
                m_queuedOpposite = false;
            }
            if (m_gameHolding != m_physicalHolding) {
                m_SimFireButton(pl, m_physicalHolding);
            }
            return;
        }

        if (m_ticksSinceLastInput < 999) {
            m_ticksSinceLastInput++;
        }

        if (player->m_isShip || (pl->m_gameState.m_isDualMode && pl->m_player2 && pl->m_player2->m_isShip)) {
            m_waitTicks = -1;
            m_queuedOpposite = false;
            if (m_gameHolding != m_physicalHolding) {
                m_SimFireButton(pl, m_physicalHolding);
            }
            return;
        }

        if (m_waitTicks == 0) {
            m_SimFireButton(pl, m_bufferedPush);
            if (m_queuedOpposite) {
                m_waitTicks = -2;
                m_queuedOpposite = false;
            } else {
                m_waitTicks = -1;
            }
        } else if (m_waitTicks > 0) {
            m_waitTicks--;
        } else if (m_waitTicks == -2) {
            m_SimFireButton(pl, !m_bufferedPush);
            m_queuedOpposite = false;
            m_waitTicks = -1;
        } else if (m_waitTicks == -1) {
            // FAILSAFE: When no buffer is active, guarantee the game's hold state
            // matches your actual physical mouse button so Wave/Mini Wave can NEVER stay stuck holding!
            if (m_gameHolding != m_physicalHolding) {
                m_SimFireButton(pl, m_physicalHolding);
            }
        }
    }

    void m_SimFireButton(PlayLayer* pl, bool push) {
        m_firingBuffered = true;
        m_gameHolding = push;
        pl->handleButton(push, 1, true);
        if (pl->m_gameState.m_isDualMode && (!pl->m_level || !pl->m_level->m_twoPlayerMode)) {
            pl->handleButton(push, 1, false);
        }
        m_firingBuffered = false;
    }
};

static TrajectoryBufferSim s_sim;

$on_mod(Loaded) {
    s_sim.configureSettings();

    listenForSettingChanges<bool>("buffer-enabled", [](bool value) {
        s_sim.setBufferEnabled(value);
    });
    listenForSettingChanges<bool>("buffer-cube-inputs", [](bool value) {
        s_sim.setCubeBufferEnabled(value);
    });
    listenForSettingChanges<int64_t>("cube-buffer-ticks", [](int64_t value) {
        s_sim.setCustomCubeTicks(value);
    });
    listenForSettingChanges<int64_t>("wave-buffer-ticks", [](int64_t value) {
        s_sim.setCustomWaveTicks(value);
    });

    // Reuse an already-open console (e.g. another mod's) instead of failing to open a second one.
    if (!GetConsoleWindow()) AllocConsole();
    FILE* f;
    freopen_s(&f, "CONOUT$", "w", stdout);
    SetConsoleTitleA("Geode Predictive Input Buffer - Live Console");
    // Closing a console window closes the game that owns it, and Ctrl+C would too.
    if (HWND window = GetConsoleWindow()) {
        if (HMENU menu = GetSystemMenu(window, FALSE)) DeleteMenu(menu, SC_CLOSE, MF_BYCOMMAND);
    }
    SetConsoleCtrlHandler(nullptr, TRUE);
    printf("============================================================\n");
    printf(" [InputBuffer] v1.2.1 LOADED (GD 2.2091 / Geode 6.0.0)\n");
    printf(" [InputBuffer] Active in playable non-editor levels; Created tab is excluded\n");
    printf(" [InputBuffer] Cube press buffering: %s\n", s_sim.isCubeBufferEnabled() ? "ENABLED" : "DISABLED");
    printf(" [InputBuffer] F6 stages: 2/2 -> 4/4 -> 8/8 -> 16/8 -> 32/16 -> 64/32 -> 120/60 -> CUSTOM -> OFF\n");
    printf(" [InputBuffer] Custom tick sliders: Cube/Ground 0-240 | Wave 0-240\n");
    printf("============================================================\n");
    s_sim.printStage("STARTING");
}

class $modify(BufPlayLayer, PlayLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayLayer::destroyPlayer", -1000000);
        (void)self.setHookPriority("PlayLayer::playEndAnimationToPos", -1000000);
    }

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;
        // The Created tab launches editor playtests. Do not buffer in Editor levels.
        // Normal playable levels (online and downloaded) remain supported.
        s_active = level && level->m_levelType != GJLevelType::Editor;
        s_playLayer = s_active ? this : nullptr;
        if (s_active) {
            s_sim.init();
            s_sim.logLevelChanged(level);
        } else {
            s_sim.quit();
            printf("[InputBuffer] Created/editor level detected; buffering DISABLED for this level\n");
            fflush(stdout);
        }
        return true;
    }

    void destroyPlayer(PlayerObject* player, GameObject* gameObject) {
        if (s_active && s_sim.checkSimulationDeath(player)) return;
        PlayLayer::destroyPlayer(player, gameObject);
    }

    void playEndAnimationToPos(cocos2d::CCPoint p0) {
        if (s_sim.isSimulating()) return;
        PlayLayer::playEndAnimationToPos(p0);
    }

    void onQuit() {
        PlayLayer::onQuit();
        s_sim.quit();
        s_active = false;
        s_playLayer = nullptr;
    }
};

class $modify(BufHardStreak, HardStreak) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("HardStreak::addPoint", -1000000);
    }

    void addPoint(cocos2d::CCPoint p0) {
        if (s_sim.isSimulating()) return;
        HardStreak::addPoint(p0);
    }
};

class $modify(BufEffectGameObject, EffectGameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("EffectGameObject::triggerObject", -1000000);
    }

    void triggerObject(GJBaseGameLayer* p0, int p1, std::vector<int> const* p2) {
        if (s_sim.isSimulating()) return;
        EffectGameObject::triggerObject(p0, p1, p2);
    }
};

class $modify(BufGameObject, GameObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GameObject::playShineEffect", -1000000);
    }

    void playShineEffect() {
        if (s_sim.isSimulating()) return;
        GameObject::playShineEffect();
    }
};

class $modify(BufPlayerObject, PlayerObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayerObject::playSpiderDashEffect", -1000000);
        (void)self.setHookPriority("PlayerObject::incrementJumps", -1000000);
        (void)self.setHookPriority("PlayerObject::ringJump", -1000000);
    }

    void playSpiderDashEffect(cocos2d::CCPoint from, cocos2d::CCPoint to) {
        if (s_sim.isSimulating()) return;
        PlayerObject::playSpiderDashEffect(from, to);
    }

    void incrementJumps() {
        if (s_sim.isSimulating()) return;
        PlayerObject::incrementJumps();
    }

    void update(float dt) {
        if (s_active && !s_sim.isSimulating()) {
            s_sim.onPlayerUpdate(this);
        }
        PlayerObject::update(dt);
        if (s_active && s_playLayer && !s_sim.isSimulating()) {
            s_sim.setFrameDelta(dt);
        }
    }

    void ringJump(RingObject* p0, bool p1) {
        if (s_sim.isSimulating()) return;
        PlayerObject::ringJump(p0, p1);
    }
};

class $modify(BufBaseGameLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("GJBaseGameLayer::canBeActivatedByPlayer", -1000000);
        (void)self.setHookPriority("GJBaseGameLayer::handleButton", -1000000);
        (void)self.setHookPriority("GJBaseGameLayer::collisionCheckObjects", -1000000);
        (void)self.setHookPriority("GJBaseGameLayer::playerTouchedRing", -1000000);
        (void)self.setHookPriority("GJBaseGameLayer::flipGravity", -1000000);
    }

    bool canBeActivatedByPlayer(PlayerObject* p0, EffectGameObject* p1) {
        if (s_sim.isSimulating()) return false;
        return GJBaseGameLayer::canBeActivatedByPlayer(p0, p1);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        if (s_active && !s_sim.isSimulating() && !s_sim.isFiringBuffered() && button == 1 && s_playLayer && this == static_cast<GJBaseGameLayer*>(s_playLayer)) {
            if (!s_sim.interceptInput(this, down, isPlayer1)) {
                return;
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* vec, int objectsCount, float dt) {
        if (s_sim.isSimulating()) {
            std::vector<GameObject*> extra;
            extra.reserve(objectsCount);
            for (int i = 0; i < objectsCount; i++) {
                GameObject* obj = vec->at(i);
                if (!obj) continue;
                if (obj->m_objectType == GameObjectType::Solid ||
                    obj->m_objectType == GameObjectType::Hazard ||
                    obj->m_objectType == GameObjectType::AnimatedHazard ||
                    obj->m_objectType == GameObjectType::CollisionObject ||
                    obj->m_objectType == GameObjectType::Slope) {
                    extra.push_back(obj);
                }
            }
            GJBaseGameLayer::collisionCheckObjects(player, &extra, static_cast<int>(extra.size()), dt);
            return;
        }
        GJBaseGameLayer::collisionCheckObjects(player, vec, objectsCount, dt);
    }

    void playerTouchedRing(PlayerObject* player, RingObject* ring) {
        if (s_sim.isSimulating()) return;
        GJBaseGameLayer::playerTouchedRing(player, ring);
    }

    // (In 2.2091 flipGravity lives on GJBaseGameLayer; in 2.2081 it was hooked on PlayLayer.)
    void flipGravity(PlayerObject* p0, bool p1, bool p2) {
        if (s_sim.isSimulating()) return;
        GJBaseGameLayer::flipGravity(p0, p1, p2);
    }
};
