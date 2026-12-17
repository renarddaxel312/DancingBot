#include "hardware/runtime.hpp"

#include "audio/reactive.hpp"
#include "music/cache.hpp"
#include "music/clock.hpp"
#include "music/conduct.hpp"
#include "music/profile.hpp"

#include "hardware/led_matrix.hpp"
#include "hardware/servo_controller.hpp"
#include "motion/dance_engine.hpp"
#include "motion/joint_math.hpp"
#include "net/portal.hpp"

#include <Arduino.h>
#include <Wire.h>
#include <esp_random.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dancing {
namespace {

enum class MarchKind : uint8_t { None, ToOrigin, IntoRange };

constexpr float kMarchSpeedRadPerSec = 0.40f;
constexpr float kMarchArrivalRad = 0.02f;
constexpr int kRestPulseTolUs = 20;

struct Runtime {
    ConfigurationManager* config = nullptr;
    StateMachine* state = nullptr;
    Logger* logger = nullptr;
    Clock* clock = nullptr;
    ServoController* servos = nullptr;
    LedMatrix* leds = nullptr;
    JointSafetyManager safety{};
    SemaphoreHandle_t mutex = nullptr;
    float targets[kJointCount]{};
    int selectedJoint = -1;
    bool ledOverride = false;
    MatrixAnimation ledAnimation = MatrixAnimation::Off;
    bool pcaReady = false;
    bool i2cReady = false;
    bool driveServos = false;
    bool restHold = false;
    bool restParking = false;
    float restGoal[kJointCount]{};
    bool restParked = false;
    MarchKind march = MarchKind::None;
    uint8_t marchJoint = 0;
    bool danceAfterMarch = false;
    bool idleTiming = false;
    uint32_t idleSinceMs = 0;
    float simPose[kJointCount]{};
    float filteredEnergy = 0.0f;
    SafetyOutput last{};
    uint16_t servoHz = 0;
    uint16_t ledHz = 0;
    uint16_t danceHz = 0;
    SpotifyStatus playback{};
    MusicClock musicClock{};
    MusicProfile profile{};
    float beatPhase = -1.0f;
    float musicValence = 0.5f;
    float musicEnergy = 0.0f;
    bool musicTint = false;
    GenreFamily musicGenre = GenreFamily::Unknown;
    DanceStyle shownStyle = DanceStyle::Groove;
    bool profileActive = false;
    bool profileHeld = false;
    float audioAlpha = 0.0f;
    bool audioFresh = false;
    bool audioWasFresh = false;
    float audioLedGain = 1.0f;
    float audioLedAccent = 0.0f;
    float audioLedLow = 0.0f;
    float audioLedMid = 0.0f;
    float audioLedHigh = 0.0f;
    bool audioLedLive = false;
    uint32_t audioSequence = 0;
    uint32_t audioAgeMs = 0;
    char apiLog[RuntimeView::kApiLogLines][RuntimeView::kApiLogCapacity]{};
    uint8_t apiLogCount = 0;
    uint8_t apiLogNext = 0;
};

std::atomic<uint32_t> gServoLoops{0};
std::atomic<uint32_t> gLedLoops{0};
std::atomic<uint32_t> gDanceLoops{0};

Runtime g;

void lock() {
    if (g.mutex != nullptr) {
        xSemaphoreTake(g.mutex, portMAX_DELAY);
    }
}

void unlock() {
    if (g.mutex != nullptr) {
        xSemaphoreGive(g.mutex);
    }
}

void cancelMarch() {
    g.march = MarchKind::None;
    g.danceAfterMarch = false;
}

const char* styleName(DanceStyle style) {
    switch (style) {
        case DanceStyle::Robot:
            return "robot";
        case DanceStyle::Wave:
            return "wave";
        case DanceStyle::Groove:
            break;
    }
    return "groove";
}

DanceStyle randomDanceStyle() {
    switch (esp_random() % 3u) {
        case 1:
            return DanceStyle::Robot;
        case 2:
            return DanceStyle::Wave;
        default:
            return DanceStyle::Groove;
    }
}

float marchTarget(uint8_t index) {
    const JointConfig& joint = g.safety.joint(index);
    if (g.march == MarchKind::ToOrigin) {
        return joint.virtualNeutral;
    }
    return virtualInsideCalibration(joint, g.safety.command(index));
}

bool marchJointDone(uint8_t index) {
    if (index >= kJointCount || !g.safety.joint(index).calibrated) {
        return true;
    }
    if (g.march == MarchKind::IntoRange) {
        return !virtualPulseOutsideCalibration(g.safety.joint(index), g.safety.command(index));
    }
    return std::fabs(g.safety.command(index) - marchTarget(index)) <= kMarchArrivalRad;
}

void finishMarch() {
    const MarchKind kind = g.march;
    const bool dance = g.danceAfterMarch && g.state != nullptr && g.state->armed() &&
                       g.state->fault() == FaultCode::None &&
                       (g.state->state() == RobotState::Dancing ||
                        g.state->state() == RobotState::ReturningToIdle);
    g.march = MarchKind::None;
    g.danceAfterMarch = false;
    if (dance) {
        g.driveServos = true;
        if (g.logger != nullptr) {
            g.logger->info("rest", "danse reprise dans les butees");
        }
    } else if (kind == MarchKind::ToOrigin && g.logger != nullptr) {
        g.logger->info("rest", "origine atteinte");
    }
}

void selectCalibrationJoint(int joint) {
    cancelMarch();
    g.driveServos = false;
    g.restHold = false;
    g.restParking = false;
    g.selectedJoint = joint;
    const uint8_t index = static_cast<uint8_t>(joint);
    if (index == kElbowJoint && g.config != nullptr) {
        JointConfig& live = g.safety.joint(index);
        applyElbowServoRange(live);
        JointConfig& stored = g.config->config().joints[index];
        stored.physicalNeutral = live.physicalNeutral;
        stored.minAngle = live.minAngle;
        stored.minPulseUs = live.minPulseUs;
        stored.neutralPulseUs = live.neutralPulseUs;
        stored.maxPulseUs = live.maxPulseUs;
    }
    g.safety.commandToNeutral(index);
    g.targets[index] = g.safety.joint(index).virtualNeutral;
}

void beginMarch(MarchKind kind, bool thenDance) {
    g.safety.freeze();
    g.march = kind;
    g.marchJoint = 0;
    g.danceAfterMarch = thenDance;
    g.driveServos = false;
    g.restHold = false;
    g.restParking = false;
    g.restParked = false;
    while (g.marchJoint < kJointCount && marchJointDone(g.marchJoint)) {
        ++g.marchJoint;
    }
    if (g.marchJoint >= kJointCount) {
        finishMarch();
    }
}

bool anyCommandOutsideDance() {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (virtualPulseOutsideCalibration(g.safety.joint(i), g.safety.command(i))) {
            return true;
        }
    }
    return false;
}

ServoFrame makeFrame(const SafetyOutput& out) {
    ServoFrame frame;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        frame.channel[i] = g.safety.joint(i).channel;
        frame.pulseUs[i] = out.joints[i].pulseUs;
        frame.enabled[i] = out.joints[i].enabled;
    }
    return frame;
}

void servoTask(void* /*unused*/) {
    uint64_t last = g.clock->monotonicMicros();
    TickType_t wake = xTaskGetTickCount();
    while (true) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(20));
        const uint64_t now = g.clock->monotonicMicros();
        float dt = static_cast<float>(now - last) / 1000000.0f;
        last = now;

        ServoFrame frame;
        lock();
        bool enable[kJointCount] = {};
        const bool armedQuiet = g.state->armed() && g.state->fault() == FaultCode::None;
        const bool marching = g.march != MarchKind::None && armedQuiet;
        const bool holdRest = !marching && (g.restHold || g.restParking) && armedQuiet;
        if (marching) {
            for (uint8_t i = 0; i < kJointCount; ++i) {
                enable[i] = g.safety.joint(i).calibrated;
                if (i == g.marchJoint) {
                    g.targets[i] = marchTarget(i);
                } else if (g.march == MarchKind::ToOrigin && i < g.marchJoint) {
                    g.targets[i] = g.safety.joint(i).virtualNeutral;
                } else {
                    g.targets[i] = g.safety.command(i);
                }
            }
        } else if (holdRest) {
            for (uint8_t i = 0; i < kJointCount; ++i) {
                g.targets[i] = g.restGoal[i];
                enable[i] = g.safety.joint(i).calibrated;
            }
        } else if (g.state->calibrationMotionPermitted() && g.selectedJoint >= 0 &&
                   g.selectedJoint < kJointCount) {
            enable[g.selectedJoint] = true;
        } else if (g.state->motionCommandsPermitted()) {
            for (uint8_t i = 0; i < kJointCount; ++i) {
                enable[i] = g.safety.joint(i).enabled && g.safety.joint(i).calibrated;
            }
        } else if (armedQuiet && g.state->state() == RobotState::Idle) {
            for (uint8_t i = 0; i < kJointCount; ++i) {
                enable[i] = g.safety.joint(i).calibrated;
                g.targets[i] = g.safety.command(i);
            }
        }
        const bool calibrating = g.state->calibrationMotionPermitted() && g.selectedJoint >= 0 &&
                                 g.selectedJoint < kJointCount;
        // En calibration l'impulsion suit le neutre de l'axe, même s'il est
        // hors de l'ancienne fenêtre 1100–1900. Le coude tendu est à 722 µs.
        const bool clampToDance = !marching && !holdRest && !calibrating;
        const float speedCap = (marching || holdRest) ? kMarchSpeedRadPerSec : 0.0f;
        SafetyOutput out = g.safety.step(g.targets, enable, dt, clampToDance, speedCap);
        if (marching && g.marchJoint < kJointCount && marchJointDone(g.marchJoint)) {
            ++g.marchJoint;
            while (g.marchJoint < kJointCount && marchJointDone(g.marchJoint)) {
                ++g.marchJoint;
            }
            if (g.marchJoint >= kJointCount) {
                finishMarch();
            }
        }
        if (g.restParking && holdRest && g.config != nullptr && g.config->config().rest.defined) {
            bool reached = true;
            for (uint8_t i = 0; i < kJointCount; ++i) {
                if (!g.safety.joint(i).calibrated) {
                    continue;
                }
                const uint16_t want =
                    virtualToPulseUsWide(g.safety.joint(i), g.config->config().rest.joint[i]);
                const int delta = static_cast<int>(out.joints[i].pulseUs) - static_cast<int>(want);
                if (delta > kRestPulseTolUs || delta < -kRestPulseTolUs) {
                    reached = false;
                }
            }
            if (reached) {
                // Tous les axes sont arrivés : une seule coupure, sur cette trame.
                g.restParking = false;
                g.restHold = false;
                g.driveServos = false;
                g.restParked = true;
                g.safety.freeze();
                g.state->handle(RobotEvent::DisarmRequested);
                for (uint8_t i = 0; i < kJointCount; ++i) {
                    out.joints[i].enabled = false;
                }
                if (g.logger != nullptr) {
                    g.logger->info("rest", "repos atteint, servos coupes");
                }
            }
        }
        g.last = out;
        frame = makeFrame(out);
        if (g.servos != nullptr && g.pcaReady) {
            g.servos->apply(frame);
        }
        unlock();
        gServoLoops.fetch_add(1, std::memory_order_relaxed);
    }
}

void ledTask(void* /*unused*/) {
    TickType_t wake = xTaskGetTickCount();
    Rgb logical[256];
    Rgb shown[256];
    bool haveShown = false;
    while (true) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(33));
        MatrixConfig matrix;
        DanceStyle style = DanceStyle::Groove;
        MatrixAnimation animation = MatrixAnimation::Off;
        float seconds = 0.0f;
        RobotState robot = RobotState::Boot;
        bool override = false;
        float beatPhase = -1.0f;
        float musicValence = 0.5f;
        float musicEnergy = 0.0f;
        float ledGain = 1.0f;
        float ledAccent = 0.0f;
        float ledLow = 0.0f;
        float ledMid = 0.0f;
        float ledHigh = 0.0f;
        bool ledLive = false;
        bool musicTint = false;
        GenreFamily musicGenre = GenreFamily::Unknown;
        lock();
        matrix = g.config->config().matrix;
        robot = g.state->state();
        style = robot == RobotState::Dancing ? g.shownStyle : g.config->config().dance.style;
        override = g.ledOverride;
        seconds = static_cast<float>(g.clock->monotonicMicros()) / 1000000.0f;
        animation = override ? g.ledAnimation : animationForState(robot, seconds);
        beatPhase = g.beatPhase;
        musicTint = g.musicTint && robot == RobotState::Dancing;
        musicValence = g.musicValence;
        musicEnergy = g.musicEnergy;
        musicGenre = g.musicGenre;
        ledGain = g.audioLedGain;
        ledAccent = g.audioLedAccent;
        ledLow = g.audioLedLow;
        ledMid = g.audioLedMid;
        ledHigh = g.audioLedHigh;
        ledLive = g.audioLedLive;
        if (robot == RobotState::Dancing && beatPhase >= 0.0f) {
            seconds = beatPhase;
        }
        unlock();
        gLedLoops.fetch_add(1, std::memory_order_relaxed);
        const bool statusFace = robot == RobotState::Fault || robot == RobotState::WifiSetup ||
                                robot == RobotState::ConnectingWifi || robot == RobotState::SpotifySetup;
        const bool idleFrozen = robot == RobotState::Idle && !override && seconds >= 1.5f;
        if (idleFrozen) {
            animation = MatrixAnimation::Sleep;
        }

        const int count = static_cast<int>(matrix.width) * matrix.height;
        if (count <= 0 || count > 256 || g.leds == nullptr) {
            continue;
        }
        float bands[8];
        const float phase = seconds - std::floor(seconds);
        // Deux pics qui avancent : un haut (jusqu'à 8 LED) et un secondaire.
        // Les autres colonnes restent à 1–2 LED.
        {
            const float peakA = phase * 8.0f;
            const float peakB = peakA + 4.0f;
            for (int i = 0; i < 8; ++i) {
                const float x = static_cast<float>(i);
                auto wrapDist = [](float a, float b) {
                    float d = std::fabs(a - b);
                    while (d >= 8.0f) {
                        d -= 8.0f;
                    }
                    if (d > 4.0f) {
                        d = 8.0f - d;
                    }
                    return d;
                };
                float main = 1.0f - wrapDist(x, peakA) / 2.0f;
                if (main < 0.0f) {
                    main = 0.0f;
                }
                float side = 1.0f - wrapDist(x, peakB) / 1.5f;
                if (side < 0.0f) {
                    side = 0.0f;
                }
                side *= 0.40f;
                float level = main * main;
                if (side * side > level) {
                    level = side * side;
                }
                bands[i] = 0.12f + 0.88f * level;
            }
        }
        Rgb target[256];
        const bool showGenreFace = musicTint && musicGenre != GenreFamily::Unknown && !override && !statusFace;
        const bool showEqualizer = !showGenreFace && musicGenre == GenreFamily::Unknown && !override &&
                                   !statusFace && robot == RobotState::Dancing;
        {
            // Cible du moment : le PC si son flux est fiable, sinon la sinusoïde interne.
            // Les colonnes suivent cette cible en continu, au plus un dixième par image.
            // Une bascule entre les deux sources ne fait donc plus sauter les LED.
            float wanted[8];
            if (ledLive) {
                float audioBands[8];
                audioEqualizerBands(ledLow, ledMid, ledHigh, ledAccent, audioBands);
                // Le flux PC règle l'énergie ; la silhouette garde des pics et des creux.
                for (int i = 0; i < 8; ++i) {
                    const float shape = 0.20f + 0.80f * bands[i];
                    float level = audioBands[i] * shape;
                    if (level < 0.12f) {
                        level = 0.12f;
                    }
                    if (level > 1.0f) {
                        level = 1.0f;
                    }
                    wanted[i] = level;
                }
            } else {
                for (int i = 0; i < 8; ++i) {
                    wanted[i] = bands[i];
                }
            }
            static float heldBands[8]{};
            static bool held = false;
            if (!held) {
                for (int i = 0; i < 8; ++i) {
                    heldBands[i] = wanted[i];
                }
                held = true;
            }
            for (int i = 0; i < 8; ++i) {
                float delta = wanted[i] - heldBands[i];
                if (delta > 0.10f) {
                    delta = 0.10f;
                } else if (delta < -0.10f) {
                    delta = -0.10f;
                }
                heldBands[i] += delta;
                bands[i] = heldBands[i];
            }
        }
        if (showGenreFace) {
            renderGenreFace(musicGenre, beatPhase, target, count);
        } else {
            if (showEqualizer) {
                animation = MatrixAnimation::Equalizer;
            }
            float drawPhase = phase;
            if (animation == MatrixAnimation::Rest) {
                drawPhase = std::fmod(seconds, 4.0f) / 4.0f;
            }
            // Genre inconnu : l'égaliseur balaye le cercle chromatique
            // (bleu → violet → rose → rouge → …) d'environ 45°/s.
            static float equalizerHue = 220.0f;
            if (showEqualizer) {
                equalizerHue += 45.0f * 0.033f;
                if (equalizerHue >= 360.0f) {
                    equalizerHue -= 360.0f;
                }
            }
            renderLogical(animation, drawPhase, style, bands, target, count,
                          showEqualizer ? equalizerHue : -1.0f);
            if (!showEqualizer) {
                tintMusical(target, count, beatPhase, musicValence, musicEnergy, musicTint);
            }
        }
        if (ledLive && robot == RobotState::Dancing && !idleFrozen && !statusFace &&
            (ledGain > 1.001f || ledGain < 0.999f)) {
            for (int i = 0; i < count; ++i) {
                const float red = static_cast<float>(target[i].r) * ledGain;
                const float green = static_cast<float>(target[i].g) * ledGain;
                const float blue = static_cast<float>(target[i].b) * ledGain;
                target[i].r = static_cast<uint8_t>(red > 255.0f ? 255.0f : red);
                target[i].g = static_cast<uint8_t>(green > 255.0f ? 255.0f : green);
                target[i].b = static_cast<uint8_t>(blue > 255.0f ? 255.0f : blue);
            }
        }
        if (!haveShown || idleFrozen) {
            for (int i = 0; i < count; ++i) {
                shown[i] = target[i];
            }
            haveShown = true;
        } else {
            blendFrames(shown, target, count, 0.35f, logical);
            for (int i = 0; i < count; ++i) {
                shown[i] = logical[i];
            }
        }
        g.leds->showLogical(shown, count, matrix.maxBrightnessPercent);
    }
}

void danceTask(void* /*unused*/) {
    DanceEngine engine;
    bool started = false;
    bool wasDriving = false;
    uint64_t last = g.clock->monotonicMicros();
    TickType_t wake = xTaskGetTickCount();
    uint32_t lastServo = 0;
    uint32_t lastLed = 0;
    uint32_t lastDance = 0;
    uint32_t stamp = millis();
    bool onReference = false;
    DanceStyle referenceStyle = DanceStyle::Groove;
    char referenceTrack[kTrackIdCapacity] = {};
    MotionCue heldCue{};
    DanceStyle heldStyle = DanceStyle::Groove;
    bool haveHeld = false;
    bool haveOrigin = false;
    float danceOrigin[kJointCount]{};
    while (true) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
        const uint64_t now = g.clock->monotonicMicros();
        float dt = static_cast<float>(now - last) / 1000000.0f;
        last = now;
        if (!(dt > 0.0f) || dt > 0.2f) {
            dt = 0.01f;
        }

        DanceParameters params;
        bool driving = false;
        bool returning = false;
        bool resume = false;
        lock();
        const DanceConfig dance = g.config->config().dance;
        params.bpm = dance.manualBpm;
        params.phaseOffset = dance.phaseOffset;
        params.wristRollAmplitude = dance.wristRollAmplitude;
        params.style = dance.style;
        const RobotState robot = g.state->state();
        const bool live = robot == RobotState::ManualControl || robot == RobotState::Dancing;
        params.targetEnergy = live ? dance.manualEnergy : 0.0f;
        returning = robot == RobotState::ReturningToIdle;
        driving = g.driveServos && g.state->motionCommandsPermitted();
        if (driving && !wasDriving) {
            resume = true;
            haveOrigin = true;
            for (uint8_t i = 0; i < kJointCount; ++i) {
                danceOrigin[i] = g.safety.command(i);
            }
        }
        wasDriving = driving;
        MusicProfile profile = g.profile;
        char playingId[kTrackIdCapacity] = {};
        std::strncpy(playingId, g.playback.trackId, sizeof(playingId) - 1);
        JointConfig joints[kJointCount];
        for (uint8_t i = 0; i < kJointCount; ++i) {
            joints[i] = g.config->config().joints[i];
        }
        const int16_t beatOffset = dance.beatOffsetMs;
        const AudioReactiveConfig audioCfg = g.config->config().reactive;
        const MusicClock clock = g.musicClock;
        unlock();

        reactiveSetConfig(audioCfg);
        reactiveNoteDancing(robot == RobotState::Dancing);
        ReactiveView audio;
        reactiveAdvance(millis(), dt, audio);

        if (!started) {
            engine.reset(params);
            started = true;
        } else {
            engine.setParameters(params);
        }
        if (resume) {
            engine.resumeFrom(kIdlePose);
        }
        MotionCue cue;
        float beatPhase = -1.0f;
        uint32_t beatIndex = 0;
        const float clockBpm = featurePresent(profile, kFeatureTempo) ? profile.tempo : params.bpm;
        const bool onBeat = clock.beatAt(millis(), clockBpm, beatOffset, beatPhase, beatIndex);
        const bool sameTrack = playingId[0] != '\0' && std::strcmp(profile.trackId, playingId) == 0;
        DanceStyle shown = params.style;
        // Un profil mesuré de ce morceau lance la danse procédurale. Au changement
        // de titre, la dernière cue procédurale continue jusqu'à ReccoBeats.
        if (sameTrack) {
            fillMotionCue(profile, joints, beatIndex, cue);
            if (cue.active && profile.genre != GenreFamily::Unknown &&
                (profile.genreSource == FeatureSource::Measured ||
                 profile.genreSource == FeatureSource::Simulated)) {
                shown = biasFor(profile.genre).styleHint;
                engine.setStyle(shown);
                heldStyle = shown;
            }
            if (cue.active) {
                heldCue = cue;
                haveHeld = true;
            }
        }
        // Une transition Spotify peut vider l'identifiant un instant, ou passer par le retour au repos.
        // Tant que le robot danse ou se remet en place, la dernière danse procédurale tient.
        const bool performing =
            robot == RobotState::Dancing || robot == RobotState::ReturningToIdle || driving;
        const bool holding = holdPreviousProcedural(sameTrack, haveHeld, performing);
        if (holding) {
            cue = heldCue;
            shown = heldStyle;
            engine.setStyle(shown);
        }
        const bool referenceDance = !cue.active && (robot == RobotState::Dancing || driving);
        bool pickedReference = false;
        if (referenceDance) {
            const bool otherTrack = std::strcmp(referenceTrack, playingId) != 0;
            if (!onReference || otherTrack) {
                referenceStyle = randomDanceStyle();
                onReference = true;
                std::strncpy(referenceTrack, playingId, sizeof(referenceTrack) - 1);
                referenceTrack[sizeof(referenceTrack) - 1] = '\0';
                pickedReference = true;
            }
            shown = referenceStyle;
            engine.setStyle(shown);
        } else {
            onReference = false;
        }
        engine.setMotionCue(cue.active ? &cue : nullptr);
        if (onBeat && cue.active && cue.bpmFromMusic && sameTrack) {
            const float wrapped = std::fmod(engine.theta(), kTwoPi);
            float beatError = beatPhase * kTwoPi - wrapped;
            if (beatError > 3.14159265f) {
                beatError -= kTwoPi;
            } else if (beatError < -3.14159265f) {
                beatError += kTwoPi;
            }
            engine.correctPhase(beatError, 0.25f, dt);
        }
        engine.step(dt);

        lock();
        for (uint8_t i = 0; i < kJointCount; ++i) {
            g.simPose[i] = engine.pose()[i];
            if (g.march != MarchKind::None) {
                // Le défilé possède les consignes.
            } else if (g.restHold || g.restParking) {
                g.targets[i] = g.restGoal[i];
            } else if (driving && haveOrigin && g.driveServos && g.state->motionCommandsPermitted()) {
                const float procedural = danceOrigin[i] + (engine.pose()[i] - kIdlePose[i]);
                float audioTerm = 0.0f;
                if (i == static_cast<uint8_t>(JointId::WristPitch)) {
                    audioTerm = audio.wristRad;
                } else if (i == static_cast<uint8_t>(JointId::WristRoll)) {
                    audioTerm = audio.panelRad;
                }
                g.targets[i] = mixHead(procedural, audio.alpha, audioTerm);
            }
        }
        g.audioAlpha = audio.alpha;
        g.audioFresh = audio.fresh;
        g.audioLedGain = audio.ledGain;
        g.audioLedAccent = audio.ledAccent;
        g.audioLedLow = audio.ledLow;
        g.audioLedMid = audio.ledMid;
        g.audioLedHigh = audio.ledHigh;
        g.audioLedLive = audio.ledLive;
        g.audioSequence = audio.sequence;
        g.audioAgeMs = audio.ageMs;
        if (audio.fresh != g.audioWasFresh && g.logger != nullptr) {
            g.logger->info("audio", audio.fresh ? "flux pc recu" : "flux pc perdu, alpha vers 0");
        }
        g.audioWasFresh = audio.fresh;
        g.filteredEnergy = engine.filteredEnergy();
        float shownBeat = beatPhase;
        bool beatKnown = onBeat;
        if (holding) {
            float wrapped = std::fmod(engine.theta(), kTwoPi);
            if (wrapped < 0.0f) {
                wrapped += kTwoPi;
            }
            shownBeat = wrapped / kTwoPi;
            beatKnown = true;
        }
        g.beatPhase = beatKnown ? shownBeat : -1.0f;
        g.musicTint = cue.active;
        g.musicGenre = cue.active ? profile.genre : GenreFamily::Unknown;
        g.shownStyle = shown;
        g.musicValence = cue.valence;
        g.musicEnergy = cue.energyFromMusic ? cue.energy : params.targetEnergy;
        g.profileActive = cue.active;
        g.profileHeld = holding && cue.active;
        const RobotState nowState = g.state->state();
        const bool restDefined = g.config->config().rest.defined;
        if (g.march != MarchKind::None) {
            g.idleTiming = false;
        } else if (nowState == RobotState::Idle && restDefined && g.state->fault() == FaultCode::None) {
            if (!g.idleTiming) {
                g.idleTiming = true;
                g.idleSinceMs = millis();
            } else if (!g.restParking && !g.restParked &&
                       static_cast<int32_t>(millis() - g.idleSinceMs) >= 60000) {
                bool alreadyThere = !g.state->armed();
                if (alreadyThere) {
                    for (uint8_t i = 0; i < kJointCount; ++i) {
                        if (std::fabs(g.safety.command(i) - g.config->config().rest.joint[i]) > 0.05f) {
                            alreadyThere = false;
                        }
                    }
                }
                if (alreadyThere) {
                    g.restParked = true;
                } else if (g.state->armed() || g.state->handle(RobotEvent::ArmRequested)) {
                    g.safety.freeze();
                    for (uint8_t i = 0; i < kJointCount; ++i) {
                        g.restGoal[i] = g.config->config().rest.joint[i];
                        g.targets[i] = g.restGoal[i];
                    }
                    g.driveServos = false;
                    g.restParked = false;
                    g.restHold = false;
                    g.restParking = true;
                }
            }
        } else if (nowState != RobotState::Idle) {
            g.idleTiming = false;
            g.restParked = false;
        }
        const bool settled = returning && poseNearIdle(g.simPose, g.filteredEnergy);
        if (settled) {
            g.state->handle(RobotEvent::RestReached);
        }
        const bool profileDance = cue.active;
        const bool adaptive = dance.mode == DanceMode::Adaptive;
        unlock();
        static int danceKind = -1;
        const int kind = profileDance ? 2 : (adaptive ? 1 : 0);
        if ((kind != danceKind || pickedReference) && g.logger != nullptr) {
            danceKind = kind;
            if (kind == 2) {
                g.logger->info("music", "danse sur le profil du morceau");
            } else if (referenceDance) {
                g.logger->infof("music", "danse de reference, style %s", styleName(referenceStyle));
            } else if (kind == 1) {
                g.logger->info("music", "mode adaptatif, equations de reference en attendant le profil");
            } else {
                g.logger->info("music", "mode reference");
            }
        }
        gDanceLoops.fetch_add(1, std::memory_order_relaxed);

        const uint32_t nowMs = millis();
        if (nowMs - stamp >= 1000u) {
            lock();
            const uint32_t servoNow = gServoLoops.load(std::memory_order_relaxed);
            const uint32_t ledNow = gLedLoops.load(std::memory_order_relaxed);
            const uint32_t danceNow = gDanceLoops.load(std::memory_order_relaxed);
            g.servoHz = static_cast<uint16_t>(servoNow - lastServo);
            g.ledHz = static_cast<uint16_t>(ledNow - lastLed);
            g.danceHz = static_cast<uint16_t>(danceNow - lastDance);
            unlock();
            lastServo = servoNow;
            lastLed = ledNow;
            lastDance = danceNow;
            stamp = nowMs;
        }
    }
}

void scanI2c() {
    if (!g.i2cReady || g.logger == nullptr) {
        return;
    }
    lock();
    g.logger->info("i2c", "scan");
    int found = 0;
    for (uint8_t address = 1; address < 127; ++address) {
        Wire.beginTransmission(address);
        if (Wire.endTransmission() == 0) {
            g.logger->infof("i2c", "appareil 0x%02x", address);
            ++found;
        }
    }
    g.logger->infof("i2c", "total %d", found);
    unlock();
}

bool parseInt(const char* text, int& value) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    char* end = nullptr;
    const long parsed = std::strtol(text, &end, 10);
    if (end == text || *end != '\0') {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

bool persist(bool withSecrets);

void printHelp() {
    if (g.logger == nullptr) {
        return;
    }
    g.logger->info("cmd", "i2c | pca | status | cal N | exit | arm | disarm");
    g.logger->info("cmd", "jog US | origin | setorigin | min | max | invert | done");
    g.logger->info("cmd", "zone ok | save");
    g.logger->info("cmd", "led off|face|sleep|heart|note|eq|error|wifi|auto");
    g.logger->info("cmd", "sim  (danse calculee, servos non commandes)");
    g.logger->info("cmd", "webpass  (nouveau mot de passe d'interface, affiche une fois)");
    g.logger->info("cmd", "spotify clear");
    g.logger->info("cmd", "simprofile slow|fast|soft|loud|empty  (aucun servo)");
    g.logger->info("cmd", "beat MS");
    g.logger->info("cmd", "audio | audio motion on|off | audio led on|off");
    g.logger->info("cmd", "audio latency|stale|wrist|panel|port N");
}

void handleLine(char* line) {
    char* command = std::strtok(line, " ");
    char* arg = std::strtok(nullptr, " ");
    if (command == nullptr) {
        return;
    }
    if (std::strcmp(command, "help") == 0) {
        printHelp();
        return;
    }
    if (std::strcmp(command, "i2c") == 0) {
        scanI2c();
        return;
    }
    if (std::strcmp(command, "pca") == 0) {
        lock();
        const bool up = g.servos != nullptr && g.servos->connected();
        const bool ready = g.pcaReady;
        unlock();
        g.logger->infof("pca", "present=%s pret=%s", up ? "oui" : "non", ready ? "oui" : "non");
        return;
    }
    if (std::strcmp(command, "status") == 0) {
        lock();
        g.logger->infof("state", "etat=%s sel=%d mouvement=%s calibration=%s",
                        g.state->stateName(), g.selectedJoint,
                        g.state->motionCommandsPermitted() ? "oui" : "non",
                        g.state->calibrationMotionPermitted() ? "oui" : "non");
        g.logger->info("state", "bras tendu = neutre. Coude 20 deg, sorties coupees tant que non arme");
        unlock();
        return;
    }
    if (std::strcmp(command, "webpass") == 0) {
        runtimeRenewAdminPassword();
        return;
    }
    if (std::strcmp(command, "spotify") == 0) {
        if (arg != nullptr && std::strcmp(arg, "clear") == 0) {
            const RuntimeReply reply = runtimeClearSpotify();
            g.logger->info("spotify", reply.ok ? "association retiree" : "retrait refuse");
        } else {
            g.logger->info("spotify", "spotify clear uniquement");
        }
        return;
    }
    if (std::strcmp(command, "sim") == 0) {
        DanceParameters params;
        lock();
        const DanceConfig dance = g.config->config().dance;
        unlock();
        params.bpm = dance.manualBpm;
        params.targetEnergy = dance.manualEnergy;
        params.phaseOffset = dance.phaseOffset;
        params.wristRollAmplitude = dance.wristRollAmplitude;
        params.style = dance.style;
        DanceEngine engine;
        engine.reset(params);
        for (int i = 0; i < 100; ++i) {
            engine.step(0.02f);
        }
        g.logger->info("sim", "simulation seule. Aucune consigne servo.");
        for (uint8_t i = 0; i < kJointCount; ++i) {
            const int millirad = static_cast<int>(engine.pose()[i] * 1000.0f);
            g.logger->infof("sim", "q%u=%d mrad", i, millirad);
        }
        return;
    }
    if (std::strcmp(command, "simprofile") == 0) {
        const MusicProfile profile = simulatedProfile(arg == nullptr ? "slow" : arg);
        lock();
        g.profile = profile;
        unlock();
        g.logger->info("music", "profil simule. Aucune consigne servo.");
        return;
    }
    if (std::strcmp(command, "beat") == 0) {
        int value = 0;
        if (!parseInt(arg, value) || value < -2000 || value > 2000) {
            g.logger->warn("music", "usage: beat -2000..2000");
            return;
        }
        lock();
        if (g.config != nullptr) {
            g.config->config().dance.beatOffsetMs = static_cast<int16_t>(value);
        }
        unlock();
        if (!persist(false) && g.logger != nullptr) {
            g.logger->warn("music", "decalage non sauve");
        }
        return;
    }
    if (std::strcmp(command, "audio") == 0) {
        char* value = std::strtok(nullptr, " ");
        if (arg == nullptr) {
            const ReactiveView view = reactiveView();
            const int alpha = static_cast<int>(view.alpha * 100.0f);
            g.logger->infof("audio", "alpha=%d fresh=%u seq=%lu age=%lu", alpha, view.fresh ? 1u : 0u,
                            static_cast<unsigned long>(view.sequence), static_cast<unsigned long>(view.ageMs));
            return;
        }
        lock();
        AudioReactiveConfig cfg = g.config != nullptr ? g.config->config().reactive : AudioReactiveConfig{};
        unlock();
        bool changed = false;
        if (std::strcmp(arg, "motion") == 0 && value != nullptr) {
            if (std::strcmp(value, "on") == 0) {
                cfg.motionEnabled = true;
                changed = true;
            } else if (std::strcmp(value, "off") == 0) {
                cfg.motionEnabled = false;
                changed = true;
            }
        } else if (std::strcmp(arg, "led") == 0 && value != nullptr) {
            if (std::strcmp(value, "on") == 0) {
                cfg.ledEnabled = true;
                changed = true;
            } else if (std::strcmp(value, "off") == 0) {
                cfg.ledEnabled = false;
                changed = true;
            }
        } else if (value != nullptr &&
                   (std::strcmp(arg, "latency") == 0 || std::strcmp(arg, "stale") == 0 ||
                    std::strcmp(arg, "wrist") == 0 || std::strcmp(arg, "panel") == 0 ||
                    std::strcmp(arg, "port") == 0)) {
            int number = 0;
            if (parseInt(value, number)) {
                if (std::strcmp(arg, "latency") == 0 && number >= -500 && number <= 500) {
                    cfg.latencyMs = static_cast<int16_t>(number);
                    changed = true;
                } else if (std::strcmp(arg, "wrist") == 0 && number >= -200 && number <= 200) {
                    cfg.wristLatencyMs = static_cast<int16_t>(number);
                    changed = true;
                } else if (std::strcmp(arg, "panel") == 0 && number >= -200 && number <= 200) {
                    cfg.panelLatencyMs = static_cast<int16_t>(number);
                    changed = true;
                } else if (std::strcmp(arg, "stale") == 0 && number >= 80 && number <= 2000) {
                    cfg.staleMs = static_cast<uint16_t>(number);
                    changed = true;
                } else if (std::strcmp(arg, "port") == 0 && number >= 1024 && number <= 65535) {
                    cfg.port = static_cast<uint16_t>(number);
                    changed = true;
                }
            }
        }
        if (!changed) {
            g.logger->warn("audio", "usage: audio | motion on|off | led on|off | latency|stale|wrist|panel|port N");
            return;
        }
        lock();
        if (g.config != nullptr) {
            g.config->config().reactive = cfg;
        }
        unlock();
        reactiveSetConfig(cfg);
        if (!persist(false)) {
            g.logger->warn("audio", "reglage non sauve");
        }
        return;
    }
    if (std::strcmp(command, "led") == 0) {
        lock();
        if (arg == nullptr || std::strcmp(arg, "auto") == 0) {
            g.ledOverride = false;
        } else if (std::strcmp(arg, "off") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Off;
        } else if (std::strcmp(arg, "face") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Happy;
        } else if (std::strcmp(arg, "sleep") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Sleep;
        } else if (std::strcmp(arg, "heart") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Heart;
        } else if (std::strcmp(arg, "note") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Note;
        } else if (std::strcmp(arg, "eq") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Equalizer;
        } else if (std::strcmp(arg, "error") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Error;
        } else if (std::strcmp(arg, "wifi") == 0) {
            g.ledOverride = true;
            g.ledAnimation = MatrixAnimation::Wifi;
        }
        unlock();
        return;
    }

    lock();
    if (std::strcmp(command, "cal") == 0) {
        int joint = -1;
        if (!parseInt(arg, joint) || joint < 0 || joint >= kJointCount) {
            g.logger->warn("cal", "usage: cal 0..4");
        } else if (g.state->handle(RobotEvent::EnterCalibration)) {
            selectCalibrationJoint(joint);
            g.logger->infof("cal", "axe %d neutre %u us", joint,
                            g.safety.joint(static_cast<uint8_t>(joint)).neutralPulseUs);
        } else {
            g.logger->warn("cal", "refuse");
        }
    } else if (std::strcmp(command, "exit") == 0) {
        cancelMarch();
        g.selectedJoint = -1;
        g.safety.holdOrigin();
        g.state->handle(RobotEvent::ExitCalibration);
    } else if (std::strcmp(command, "arm") == 0) {
        if (g.state->handle(RobotEvent::ArmRequested)) {
            g.logger->info("arm", "sorties autorisees pour l'axe en calibration");
        } else {
            g.logger->warn("arm", "refuse : calibration requise, ou cinq axes et zone pour la danse");
        }
    } else if (std::strcmp(command, "disarm") == 0) {
        cancelMarch();
        g.driveServos = false;
        g.restHold = false;
        g.restParking = false;
        g.state->handle(RobotEvent::DisarmRequested);
        g.logger->info("arm", "sorties coupees");
    } else if (std::strcmp(command, "origin") == 0) {
        for (uint8_t i = 0; i < kJointCount; ++i) {
            g.targets[i] = g.safety.joint(i).virtualNeutral;
        }
        g.logger->info("move", "cible = bras tendu");
    } else if (std::strcmp(command, "jog") == 0 || std::strcmp(command, "setorigin") == 0 ||
               std::strcmp(command, "min") == 0 || std::strcmp(command, "max") == 0 ||
               std::strcmp(command, "invert") == 0) {
        if (!g.state->calibrationMotionPermitted() || g.selectedJoint < 0) {
            g.logger->warn("move", "armer d'abord : cal N puis arm");
        } else if (std::strcmp(command, "jog") == 0) {
            int delta = 0;
            if (!parseInt(arg, delta)) {
                g.logger->warn("move", "usage: jog 10");
            } else {
                const JointConfig& joint = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
                const uint16_t pulse =
                    virtualToPulseUs(joint, g.safety.command(static_cast<uint8_t>(g.selectedJoint)));
                const int next = static_cast<int>(pulse) + delta;
                const uint16_t clamped = clampPulseUs(joint, next);
                g.targets[g.selectedJoint] = pulseUsToVirtual(joint, clamped);
                g.logger->infof("move", "axe %d impulsion %u", g.selectedJoint, clamped);
            }
        } else if (std::strcmp(command, "invert") == 0) {
            JointConfig& joint = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
            joint.inverted = !joint.inverted;
            g.config->config().joints[g.selectedJoint].inverted = joint.inverted;
            g.logger->infof("cal", "axe %d inverse=%s", g.selectedJoint, joint.inverted ? "oui" : "non");
        } else {
            CalibrationCapture what = CalibrationCapture::Origin;
            if (std::strcmp(command, "min") == 0) {
                what = CalibrationCapture::Min;
            } else if (std::strcmp(command, "max") == 0) {
                what = CalibrationCapture::Max;
            }
            if (g.safety.capture(static_cast<uint8_t>(g.selectedJoint), what)) {
                g.config->config().joints[g.selectedJoint] = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
                g.targets[g.selectedJoint] = g.safety.joint(static_cast<uint8_t>(g.selectedJoint)).virtualNeutral;
                g.logger->info("cal", "butee enregistree en RAM");
            } else {
                g.logger->warn("cal", "butee refusee");
            }
        }
    } else if (std::strcmp(command, "done") == 0) {
        if (g.state->state() != RobotState::Calibration || g.selectedJoint < 0) {
            g.logger->warn("cal", "usage: cal N puis done");
        } else {
            JointConfig& joint = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
            joint.calibrated = true;
            joint.enabled = true;
            g.config->config().joints[g.selectedJoint] = joint;
            bool all = true;
            for (uint8_t i = 0; i < kJointCount; ++i) {
                if (!g.safety.joint(i).calibrated) {
                    all = false;
                }
            }
            if (all) {
                g.config->config().workspaceValidated = true;
            }
            g.state->setMechanicalReady(all, g.config->config().workspaceValidated);
            g.logger->infof("cal", "axe %d marque, neutre %u us. save pour la flash", g.selectedJoint,
                            joint.neutralPulseUs);
        }
    } else if (std::strcmp(command, "zone") == 0) {
        if (arg == nullptr || std::strcmp(arg, "ok") != 0) {
            g.logger->warn("zone", "usage: zone ok");
        } else {
            g.config->config().workspaceValidated = true;
            bool all = true;
            for (uint8_t i = 0; i < kJointCount; ++i) {
                if (!g.safety.joint(i).calibrated) {
                    all = false;
                }
            }
            g.state->setMechanicalReady(all, true);
            g.logger->warn("zone", "drapeau pose par l'operateur. Aucune mesure de zone.");
        }
    } else if (std::strcmp(command, "save") == 0) {
        if (g.config->saveConfig()) {
            g.logger->info("config", "enregistree");
        } else {
            g.logger->warn("config", "echec");
        }
    } else {
        g.logger->warn("cmd", "inconnu, help");
    }
    unlock();
}

char gLine[80];
uint8_t gLineLength = 0;

}  // namespace

void hardwareStart(ConfigurationManager& config, StateMachine& state, Logger& logger, Clock& clock) {
    g.config = &config;
    g.state = &state;
    g.logger = &logger;
    g.clock = &clock;
    g.safety.reset(config.config().joints);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        g.targets[i] = config.config().joints[i].virtualNeutral;
    }
    if (config.config().rest.defined && config.allJointsCalibrated()) {
        g.safety.seed(config.config().rest.joint, false);
        for (uint8_t i = 0; i < kJointCount; ++i) {
            g.restGoal[i] = config.config().rest.joint[i];
            g.targets[i] = g.restGoal[i];
        }
        if (g.state->handle(RobotEvent::ArmRequested)) {
            beginMarch(MarchKind::ToOrigin, false);
            if (g.march == MarchKind::ToOrigin) {
                logger.info("rest", "retour a l'origine, un axe a la fois");
            }
        }
    }
    g.mutex = xSemaphoreCreateMutex();

    static ServoController servos(config.config().gpio.pcaAddress);
    g.servos = &servos;
    g.pcaReady = servos.begin(config.config().gpio);
    g.i2cReady = true;
    if (g.pcaReady) {
        logger.info("pca", "OE haut, canaux off. Bras tendu, coude a 20 deg, aucune impulsion active.");
    } else {
        logger.warn("pca", "PCA9685 absent ou muet. Sorties laissees coupees.");
    }

    static LedMatrix leds;
    g.leds = &leds;
    const int count = static_cast<int>(config.config().matrix.width) * config.config().matrix.height;
    if (count > 0 && count <= 256) {
        leds.begin(config.config().gpio.ledData, config.config().matrix);
        logger.infof("led", "matrice eteinte, data gpio %d, luminosite plafond 25 pourcent",
                     static_cast<int>(config.config().gpio.ledData));
    }

    xTaskCreatePinnedToCore(servoTask, "servos", 4096, nullptr, 10, nullptr, 1);
    xTaskCreatePinnedToCore(danceTask, "dance", 6144, nullptr, 6, nullptr, 1);
    xTaskCreatePinnedToCore(ledTask, "leds", 8192, nullptr, 4, nullptr, 1);
    logger.info("boot", "Danse simulee. Les servos ne la suivent qu'apres armement et envoi explicite.");
}

namespace {

void replyMessage(RuntimeReply& reply, bool ok, const char* text) {
    reply.ok = ok;
    if (text == nullptr) {
        reply.message[0] = '\0';
        return;
    }
    std::strncpy(reply.message, text, sizeof(reply.message) - 1);
    reply.message[sizeof(reply.message) - 1] = '\0';
}

bool everyJointMarked() {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!g.safety.joint(i).calibrated) {
            return false;
        }
    }
    return true;
}

void acceptZoneWhenMarked() {
    if (g.config == nullptr || g.state == nullptr || !everyJointMarked()) {
        return;
    }
    g.config->config().workspaceValidated = true;
    g.state->setMechanicalReady(true, true);
}

const char* motionRefusal() {
    static char text[72];
    if (g.state->fault() != FaultCode::None) {
        return "defaut actif";
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!g.safety.joint(i).calibrated) {
            std::snprintf(text, sizeof(text), "axe %u pas marque", i);
            return text;
        }
    }
    if (g.config == nullptr || !g.config->config().workspaceValidated) {
        return "bouton Zone vue";
    }
    if (!g.state->armed()) {
        return "clique Armer";
    }
    const RobotState robot = g.state->state();
    if (robot != RobotState::Dancing && robot != RobotState::ManualControl &&
        robot != RobotState::ReturningToIdle) {
        return "lance une lecture ou Danse manuelle";
    }
    return "envoi refuse";
}

bool persist(bool withSecrets) {
    ByteBlob configBlob;
    ByteBlob secretBlob;
    lock();
    const bool configOk = g.config != nullptr && encodeConfig(g.config->config(), configBlob) == ConfigError::Ok;
    const bool secretOk =
        !withSecrets || (g.config != nullptr && encodeSecrets(g.config->secrets(), secretBlob) == ConfigError::Ok);
    ConfigurationManager* config = g.config;
    unlock();
    if (!configOk || !secretOk || config == nullptr) {
        return false;
    }
    if (!config->writeConfigBlob(configBlob)) {
        return false;
    }
    return !withSecrets || config->writeSecretsBlob(secretBlob);
}

void issueAdminPassword() {
    uint8_t entropy[16] = {};
    esp_fill_random(entropy, sizeof(entropy));
    char password[kAdminPasswordCapacity] = {};
    if (!fillAdminPassword(password, sizeof(password), entropy, sizeof(entropy))) {
        return;
    }
    lock();
    const bool stored = g.config != nullptr && g.config->setAdminPassword(password);
    unlock();
    if (!stored || !persist(true)) {
        std::memset(password, 0, sizeof(password));
        return;
    }
    Serial.println("interface: mot de passe a recopier, il ne sera plus affiche");
    Serial.println(password);
    std::memset(password, 0, sizeof(password));
}

}  // namespace

const char* restPoseFromPulses(const uint16_t pulses[kJointCount], float pose[kJointCount]) {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const JointConfig& joint = g.safety.joint(i);
        if (!joint.calibrated) {
            return "axe pas marque";
        }
        if (pulses[i] < 400 || pulses[i] > 2800) {
            return "impulsion hors plage";
        }
        pose[i] = pulseUsToVirtual(joint, pulses[i]);
    }
    return nullptr;
}

void leaveModesThatHideTheArm() {
    if (g.state->state() == RobotState::Calibration) {
        g.selectedJoint = -1;
        g.state->handle(RobotEvent::ExitCalibration);
    }
    if (g.state->state() == RobotState::ManualControl) {
        g.state->handle(RobotEvent::ExitManual);
    }
}

void commandRestGoal(const float pose[kJointCount], bool park) {
    cancelMarch();
    g.safety.freeze();
    for (uint8_t i = 0; i < kJointCount; ++i) {
        g.restGoal[i] = pose[i];
        g.targets[i] = pose[i];
    }
    g.driveServos = false;
    g.restParked = false;
    g.restHold = !park;
    g.restParking = park;
}

void runtimeCopy(RuntimeView& out) {
    out = RuntimeView{};
    if (g.mutex == nullptr || g.config == nullptr || g.state == nullptr) {
        return;
    }
    lock();
    out.state = g.state->state();
    out.fault = g.state->fault();
    out.armed = g.state->armed();
    out.motion = g.state->motionCommandsPermitted();
    out.calibrationMotion = g.state->calibrationMotionPermitted();
    out.selectedJoint = g.selectedJoint;
    out.driveServos = g.driveServos;
    out.restDefined = g.config->config().rest.defined;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (out.restDefined) {
            out.restPulses[i] =
                virtualToPulseUsWide(g.safety.joint(i), g.config->config().rest.joint[i]);
        }
    }
    out.bpm = g.config->config().dance.manualBpm;
    out.energyTarget = g.config->config().dance.manualEnergy;
    out.energyFiltered = g.filteredEnergy;
    out.phaseOffset = g.config->config().dance.phaseOffset;
    out.wristRoll = g.config->config().dance.wristRollAmplitude;
    out.style = g.config->config().dance.style;
    out.mode = g.config->config().dance.mode;
    out.face = g.config->config().user.faceMode;
    out.brightness = g.config->config().matrix.maxBrightnessPercent;
    out.spotifyAuto = g.config->config().dance.spotifyAuto;
    out.spotifyProvisioned = g.config->hasRefreshToken();
    const bool profileForTrack =
        g.playback.trackId[0] != '\0' && std::strcmp(g.profile.trackId, g.playback.trackId) == 0;
    const bool showProfile = profileForTrack || g.profileHeld;
    out.musicActive = g.profileActive && showProfile;
    out.musicTempo = showProfile && featurePresent(g.profile, kFeatureTempo);
    out.musicBpm = out.musicTempo ? g.profile.tempo : 0.0f;
    out.musicDanceability = showProfile && featurePresent(g.profile, kFeatureDanceability);
    out.danceability = out.musicDanceability ? g.profile.danceability : 0.0f;
    out.musicEnergy = showProfile && featurePresent(g.profile, kFeatureEnergy);
    out.musicEnergyValue = out.musicEnergy ? g.profile.energy : 0.0f;
    out.musicValence = showProfile && featurePresent(g.profile, kFeatureValence);
    out.valence = out.musicValence ? g.profile.valence : 0.0f;
    out.musicAcousticness = showProfile && featurePresent(g.profile, kFeatureAcousticness);
    out.acousticness = out.musicAcousticness ? g.profile.acousticness : 0.0f;
    out.musicLoudness = showProfile && featurePresent(g.profile, kFeatureLoudness);
    out.loudness = out.musicLoudness ? g.profile.loudness : 0.0f;
    out.audioAlpha = g.audioAlpha;
    out.audioFresh = g.audioFresh;
    out.audioAgeMs = g.audioAgeMs;
    std::strncpy(out.musicGenre,
                 genreFamilyName(showProfile ? g.profile.genre : GenreFamily::Unknown),
                 sizeof(out.musicGenre) - 1);
    out.playback = g.playback;
    out.servoHz = g.servoHz;
    out.ledHz = g.ledHz;
    out.danceHz = g.danceHz;
    out.wifiCount = g.config->wifiNetworkCount();
    std::strncpy(out.hostname, g.config->config().user.hostname, kHostnameCapacity - 1);
    out.mdnsEnabled = g.config->config().user.mdnsEnabled;
    for (uint8_t i = 0; i < kMaxWifiNetworks; ++i) {
        std::strncpy(out.ssid[i], g.config->config().wifi[i].ssid, kSsidCapacity - 1);
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const JointConfig& joint = g.safety.joint(i);
        out.joints[i].commanded = g.last.joints[i].virtualRad;
        out.joints[i].simulated = g.simPose[i];
        out.joints[i].pulseUs = g.last.joints[i].pulseUs;
        out.joints[i].minPulseUs = joint.minPulseUs;
        out.joints[i].maxPulseUs = joint.maxPulseUs;
        out.joints[i].neutralPulseUs = joint.neutralPulseUs;
        out.joints[i].maxVelocity = joint.maxVelocity;
        out.joints[i].maxAcceleration = joint.maxAcceleration;
        out.joints[i].enabled = g.last.joints[i].enabled;
        out.joints[i].calibrated = joint.calibrated;
        out.joints[i].inverted = joint.inverted;
    }
    out.apiLogCount = g.apiLogCount;
    for (uint8_t i = 0; i < g.apiLogCount; ++i) {
        const uint8_t index = static_cast<uint8_t>(
            (g.apiLogNext + RuntimeView::kApiLogLines - 1 - i) % RuntimeView::kApiLogLines);
        std::strncpy(out.apiLog[i], g.apiLog[index], RuntimeView::kApiLogCapacity - 1);
    }
    unlock();
}

RuntimeReply runtimeApply(RuntimeRequest& request) {
    RuntimeReply reply;
    if (g.mutex == nullptr || g.config == nullptr || g.state == nullptr) {
        replyMessage(reply, false, "runtime indisponible");
        return reply;
    }
    bool saveConfig = false;
    bool saveSecrets = false;
    lock();
    switch (request.action) {
        case RuntimeAction::EnterManual:
            replyMessage(reply, g.state->handle(RobotEvent::EnterManual),
                         g.state->state() == RobotState::ManualControl ? "mode manuel" : "refuse");
            break;
        case RuntimeAction::ExitManual:
            replyMessage(reply, g.state->handle(RobotEvent::ExitManual), "sortie du mode manuel");
            break;
        case RuntimeAction::Rest:
            g.driveServos = false;
            replyMessage(reply, g.state->handle(RobotEvent::ReturnToRest), "retour au repos");
            break;
        case RuntimeAction::Stop:
            cancelMarch();
            g.driveServos = false;
            g.restHold = false;
            g.restParking = false;
            g.safety.holdOrigin();
            for (uint8_t i = 0; i < kJointCount; ++i) {
                g.targets[i] = g.safety.joint(i).virtualNeutral;
            }
            g.state->handle(RobotEvent::StopMotion);
            replyMessage(reply, true, "mouvements coupes");
            break;
        case RuntimeAction::Arm:
            acceptZoneWhenMarked();
            if (g.state->handle(RobotEvent::ArmRequested)) {
                replyMessage(reply, true, "sorties armees");
            } else {
                replyMessage(reply, false, motionRefusal());
            }
            break;
        case RuntimeAction::Disarm:
            cancelMarch();
            g.driveServos = false;
            g.restHold = false;
            g.restParking = false;
            g.state->handle(RobotEvent::DisarmRequested);
            replyMessage(reply, true, "sorties coupees");
            break;
        case RuntimeAction::DriveOn:
            acceptZoneWhenMarked();
            if (!g.state->motionCommandsPermitted()) {
                g.driveServos = false;
                replyMessage(reply, false, motionRefusal());
            } else {
                cancelMarch();
                g.restHold = false;
                g.restParking = false;
                g.driveServos = true;
                replyMessage(reply, true, "simulation envoyee aux servos");
            }
            break;
        case RuntimeAction::DriveOff:
            g.driveServos = false;
            replyMessage(reply, true, "simulation seule");
            break;
        case RuntimeAction::Save:
            saveConfig = true;
            saveSecrets = true;
            replyMessage(reply, true, "enregistrement");
            break;
        case RuntimeAction::SelectJoint:
            if (request.jointIndex < 0 || request.jointIndex >= kJointCount ||
                !g.state->handle(RobotEvent::EnterCalibration)) {
                replyMessage(reply, false, "calibration refusee");
            } else {
                selectCalibrationJoint(request.jointIndex);
                replyMessage(reply, true, "axe selectionne");
            }
            break;
        case RuntimeAction::Jog:
        case RuntimeAction::CaptureOrigin:
        case RuntimeAction::CaptureMin:
        case RuntimeAction::CaptureMax:
        case RuntimeAction::Invert:
            if (!g.state->calibrationMotionPermitted() || g.selectedJoint < 0) {
                replyMessage(reply, false, "caler puis armer l'axe");
            } else if (request.action == RuntimeAction::Jog) {
                const JointConfig& joint = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
                const uint16_t pulse =
                    virtualToPulseUs(joint, g.safety.command(static_cast<uint8_t>(g.selectedJoint)));
                const int next = static_cast<int>(pulse) + request.jogUs;
                const uint16_t clamped = clampPulseUs(joint, next);
                g.targets[g.selectedJoint] = pulseUsToVirtual(joint, clamped);
                replyMessage(reply, true, "pas applique");
            } else if (request.action == RuntimeAction::Invert) {
                JointConfig& joint = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
                joint.inverted = !joint.inverted;
                g.config->config().joints[g.selectedJoint].inverted = joint.inverted;
                saveConfig = true;
                replyMessage(reply, true, "sens inverse");
            } else {
                CalibrationCapture what = CalibrationCapture::Origin;
                if (request.action == RuntimeAction::CaptureMin) {
                    what = CalibrationCapture::Min;
                } else if (request.action == RuntimeAction::CaptureMax) {
                    what = CalibrationCapture::Max;
                }
                if (!g.safety.capture(static_cast<uint8_t>(g.selectedJoint), what)) {
                    replyMessage(reply, false, "capture refusee");
                } else {
                    g.config->config().joints[g.selectedJoint] =
                        g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
                    g.targets[g.selectedJoint] =
                        g.safety.joint(static_cast<uint8_t>(g.selectedJoint)).virtualNeutral;
                    saveConfig = true;
                    replyMessage(reply, true, "capture enregistree");
                }
            }
            break;
        case RuntimeAction::MarkDone:
            if (g.state->state() != RobotState::Calibration || g.selectedJoint < 0) {
                replyMessage(reply, false, "aucun axe en calibration");
            } else {
                JointConfig& joint = g.safety.joint(static_cast<uint8_t>(g.selectedJoint));
                joint.calibrated = true;
                joint.enabled = true;
                g.config->config().joints[g.selectedJoint] = joint;
                bool all = true;
                for (uint8_t i = 0; i < kJointCount; ++i) {
                    if (!g.safety.joint(i).calibrated) {
                        all = false;
                    }
                }
                if (all) {
                    g.config->config().workspaceValidated = true;
                }
                g.state->setMechanicalReady(all, g.config->config().workspaceValidated);
                saveConfig = true;
                replyMessage(reply, true, all ? "cinq axes marques" : "axe marque");
            }
            break;
        case RuntimeAction::ZoneOk:
            g.config->config().workspaceValidated = true;
            {
                bool all = true;
                for (uint8_t i = 0; i < kJointCount; ++i) {
                    if (!g.safety.joint(i).calibrated) {
                        all = false;
                    }
                }
                g.state->setMechanicalReady(all, true);
            }
            saveConfig = true;
            replyMessage(reply, true, "drapeau de zone pose, sans mesure");
            break;
        case RuntimeAction::ApplyDance:
            if (!applyDancePatch(g.config->config(), request.dance)) {
                replyMessage(reply, false, "reglage hors limites");
            } else {
                saveConfig = true;
                replyMessage(reply, true, "danse mise a jour");
            }
            break;
        case RuntimeAction::ApplyJoint:
            if (!applyJointPatch(g.config->config(), static_cast<uint8_t>(request.jointIndex), request.joint)) {
                replyMessage(reply, false, "limites refusees");
            } else {
                const uint8_t index = static_cast<uint8_t>(request.jointIndex);
                if (index == kElbowJoint) {
                    applyElbowServoRange(g.config->config().joints[index]);
                }
                g.safety.joint(index) = g.config->config().joints[index];
                saveConfig = true;
                replyMessage(reply, true, "axe mis a jour");
            }
            break;
        case RuntimeAction::RememberWifi:
            if (!g.config->rememberWifi(request.ssid, request.wifiPassword)) {
                replyMessage(reply, false, "reseau refuse ou liste pleine");
            } else {
                g.state->setWifiConfigured(true);
                const bool asked = g.state->handle(RobotEvent::WifiConnectRequested);
                saveConfig = true;
                saveSecrets = true;
                replyMessage(reply, true, asked ? "connexion demandee" : "reseau enregistre");
            }
            break;
        case RuntimeAction::ForgetWifi:
            if (!g.config->forgetWifi(request.forgetIndex)) {
                replyMessage(reply, false, "reseau inconnu");
            } else {
                g.state->setWifiConfigured(g.config->wifiNetworkCount() > 0);
                if (g.config->wifiNetworkCount() == 0) {
                    g.state->handle(RobotEvent::WifiLost);
                }
                saveConfig = true;
                saveSecrets = true;
                replyMessage(reply, true, "reseau retire");
            }
            break;
        case RuntimeAction::RestPreview:
        case RuntimeAction::RestSave: {
            float pose[kJointCount];
            const char* rejected = request.setRestPulses ? restPoseFromPulses(request.restPulses, pose)
                                                        : "cinq impulsions attendues";
            if (rejected != nullptr) {
                replyMessage(reply, false, rejected);
                break;
            }
            leaveModesThatHideTheArm();
            if (!g.state->armed() && !g.state->handle(RobotEvent::ArmRequested)) {
                replyMessage(reply, false, motionRefusal());
                break;
            }
            commandRestGoal(pose, false);
            if (request.action == RuntimeAction::RestSave) {
                RestPose& rest = g.config->config().rest;
                rest.defined = true;
                for (uint8_t i = 0; i < kJointCount; ++i) {
                    rest.joint[i] = pose[i];
                }
                saveConfig = true;
                replyMessage(reply, true, "position de repos validee");
            } else {
                replyMessage(reply, true, "bras amene sur cette position");
            }
            break;
        }
        case RuntimeAction::RestGo:
            if (!g.config->config().rest.defined) {
                replyMessage(reply, false, "valide d'abord la position");
                break;
            }
            leaveModesThatHideTheArm();
            if (!g.state->armed() && !g.state->handle(RobotEvent::ArmRequested)) {
                replyMessage(reply, false, motionRefusal());
                break;
            }
            commandRestGoal(g.config->config().rest.joint, true);
            replyMessage(reply, true, "retour au repos");
            break;
        case RuntimeAction::None:
            replyMessage(reply, false, "action vide");
            break;
    }
    unlock();
    if (reply.ok && (saveConfig || saveSecrets) && !persist(saveSecrets)) {
        replyMessage(reply, false, "echec d'enregistrement");
    }
    std::memset(request.wifiPassword, 0, sizeof(request.wifiPassword));
    return reply;
}

void runtimeNoteWifi(RobotEvent event) {
    if (g.mutex == nullptr || g.state == nullptr) {
        return;
    }
    lock();
    g.state->handle(event);
    unlock();
}

void runtimeNoteSpotify(RobotEvent event) {
    if (g.mutex == nullptr || g.state == nullptr) {
        return;
    }
    lock();
    if (event == RobotEvent::PlaybackPaused && g.state->state() == RobotState::Dancing) {
        g.driveServos = false;
        g.restHold = false;
        g.restParking = false;
        g.safety.freeze();
        for (uint8_t i = 0; i < kJointCount; ++i) {
            g.targets[i] = g.safety.command(i);
        }
        if (g.logger != nullptr) {
            g.logger->info("spotify", "pause, servos tenus");
        }
    }
    g.state->handle(event);
    if (event == RobotEvent::PlaybackStarted && g.config != nullptr && g.config->config().rest.defined &&
        g.state->state() == RobotState::Dancing && g.state->fault() == FaultCode::None) {
        if (!g.state->armed()) {
            g.state->handle(RobotEvent::ArmRequested);
        }
        if (g.state->armed()) {
            if (g.march == MarchKind::ToOrigin) {
                g.march = MarchKind::None;
                g.danceAfterMarch = false;
            }
            if (g.march == MarchKind::IntoRange) {
                g.danceAfterMarch = true;
            } else if (anyCommandOutsideDance()) {
                beginMarch(MarchKind::IntoRange, true);
                if (g.march == MarchKind::IntoRange && g.logger != nullptr) {
                    g.logger->info("rest", "releve jusqu'aux butees, un axe a la fois");
                }
            } else {
                g.restHold = false;
                g.restParking = false;
                g.restParked = false;
                g.driveServos = true;
            }
        }
    }
    unlock();
}

void runtimeSpotifyTiming(uint32_t& pollMs, uint32_t& staleMs, bool& automatic, bool& provisioned) {
    pollMs = 2000;
    staleMs = 8000;
    automatic = true;
    provisioned = false;
    if (g.mutex == nullptr || g.config == nullptr) {
        return;
    }
    lock();
    pollMs = g.config->config().audio.spotifyPollMs;
    staleMs = g.config->config().audio.playbackStaleMs;
    automatic = g.config->config().dance.spotifyAuto;
    provisioned = g.config->hasRefreshToken();
    unlock();
}

bool runtimeCopySpotifySecrets(char* clientId, size_t clientCapacity, char* refreshToken, size_t refreshCapacity) {
    if (g.mutex == nullptr || g.config == nullptr || clientId == nullptr || refreshToken == nullptr ||
        clientCapacity < 2 || refreshCapacity < 2) {
        return false;
    }
    lock();
    const bool ready = g.config->hasRefreshToken() && g.config->secrets().spotifyClientId[0] != '\0';
    if (ready) {
        std::strncpy(clientId, g.config->secrets().spotifyClientId, clientCapacity - 1);
        clientId[clientCapacity - 1] = '\0';
        std::strncpy(refreshToken, g.config->secrets().spotifyRefreshToken, refreshCapacity - 1);
        refreshToken[refreshCapacity - 1] = '\0';
    }
    unlock();
    return ready;
}

bool runtimeReplaceSpotifyRefresh(const char* refreshToken) {
    if (g.mutex == nullptr || g.config == nullptr || !spotifyRefreshAcceptable(refreshToken)) {
        return false;
    }
    lock();
    const bool stored = g.config->setSpotifyRefreshToken(refreshToken);
    unlock();
    if (!stored) {
        return false;
    }
    if (!persist(true) && g.logger != nullptr) {
        g.logger->info("spotify", "rotation non sauvee");
    }
    return true;
}

void runtimePublishSpotify(const SpotifyStatus& status) {
    if (g.mutex == nullptr) {
        return;
    }
    lock();
    g.playback = status;
    g.musicClock.observe(status.trackId, status.progressMs, status.durationMs, status.playing, millis());
    MusicProfile cached;
    if (status.trackId[0] != '\0' && musicCache().find(status.trackId, cached)) {
        g.profile = cached;
        if (status.album[0] != '\0') {
            std::strncpy(g.profile.album, status.album, kAlbumCapacity - 1);
            g.profile.album[kAlbumCapacity - 1] = '\0';
        }
    }
    unlock();
}

bool runtimeMusicMissing(const char* trackId) {
    if (g.mutex == nullptr || trackId == nullptr || trackId[0] == '\0') {
        return false;
    }
    lock();
    MusicProfile cached;
    const bool found = musicCache().find(trackId, cached);
    if (found) {
        g.profile = cached;
    }
    const bool genrePending = found && cached.genreSource == FeatureSource::None;
    unlock();
    return !found || genrePending;
}

void runtimeNoteApi(const char* line) {
    if (g.mutex == nullptr || line == nullptr || line[0] == '\0') {
        return;
    }
    if (std::strstr(line, "access_token") != nullptr || std::strstr(line, "refresh_token") != nullptr ||
        std::strstr(line, "Bearer") != nullptr || std::strstr(line, "api_key") != nullptr) {
        line = "reponse masquee";
    }
    lock();
    char* dst = g.apiLog[g.apiLogNext];
    std::strncpy(dst, line, RuntimeView::kApiLogCapacity - 1);
    dst[RuntimeView::kApiLogCapacity - 1] = '\0';
    g.apiLogNext = static_cast<uint8_t>((g.apiLogNext + 1) % RuntimeView::kApiLogLines);
    if (g.apiLogCount < RuntimeView::kApiLogLines) {
        ++g.apiLogCount;
    }
    unlock();
}

void runtimeNoteUnanswered(const MusicProfile& profile) {
    if (g.mutex == nullptr || profile.trackId[0] == '\0') {
        return;
    }
    lock();
    MusicProfile cached;
    if (!musicCache().find(profile.trackId, cached)) {
        g.profile = profile;
    }
    unlock();
}

void runtimePublishProfile(const MusicProfile& profile) {
    if (g.mutex == nullptr || profile.trackId[0] == '\0') {
        return;
    }
    musicCache().store(profile);
    musicCacheSave();
    lock();
    g.profile = profile;
    unlock();
}

RuntimeReply runtimeProvisionSpotify(const char* clientId, const char* refreshToken) {
    RuntimeReply reply;
    if (g.mutex == nullptr || g.config == nullptr || !spotifyClientIdAcceptable(clientId) ||
        !spotifyRefreshAcceptable(refreshToken)) {
        replyMessage(reply, false, "jeton refuse");
        return reply;
    }
    char previousId[kClientIdCapacity] = {};
    char previousRefresh[kRefreshTokenCapacity] = {};
    lock();
    std::strncpy(previousId, g.config->secrets().spotifyClientId, sizeof(previousId) - 1);
    std::strncpy(previousRefresh, g.config->secrets().spotifyRefreshToken, sizeof(previousRefresh) - 1);
    const bool stored = g.config->setSpotifyClientId(clientId) && g.config->setSpotifyRefreshToken(refreshToken);
    unlock();
    if (!stored || !persist(true)) {
        lock();
        g.config->setSpotifyClientId(previousId);
        g.config->setSpotifyRefreshToken(previousRefresh);
        unlock();
        std::memset(previousId, 0, sizeof(previousId));
        std::memset(previousRefresh, 0, sizeof(previousRefresh));
        replyMessage(reply, false, stored ? "sauvegarde refusee" : "jeton refuse");
        return reply;
    }
    std::memset(previousId, 0, sizeof(previousId));
    std::memset(previousRefresh, 0, sizeof(previousRefresh));
    runtimeNoteSpotify(RobotEvent::SpotifyReady);
    replyMessage(reply, true, "spotify enregistre");
    return reply;
}

RuntimeReply runtimeClearSpotify() {
    RuntimeReply reply;
    if (g.mutex == nullptr || g.config == nullptr) {
        replyMessage(reply, false, "runtime indisponible");
        return reply;
    }
    char previousId[kClientIdCapacity] = {};
    char previousRefresh[kRefreshTokenCapacity] = {};
    lock();
    std::strncpy(previousId, g.config->secrets().spotifyClientId, sizeof(previousId) - 1);
    std::strncpy(previousRefresh, g.config->secrets().spotifyRefreshToken, sizeof(previousRefresh) - 1);
    g.config->clearSpotify();
    g.playback = SpotifyStatus{};
    unlock();
    if (!persist(true)) {
        lock();
        g.config->setSpotifyClientId(previousId);
        g.config->setSpotifyRefreshToken(previousRefresh);
        unlock();
        std::memset(previousId, 0, sizeof(previousId));
        std::memset(previousRefresh, 0, sizeof(previousRefresh));
        replyMessage(reply, false, "sauvegarde refusee");
        return reply;
    }
    std::memset(previousId, 0, sizeof(previousId));
    std::memset(previousRefresh, 0, sizeof(previousRefresh));
    runtimeNoteSpotify(RobotEvent::SpotifyCleared);
    replyMessage(reply, true, "spotify retire");
    return reply;
}

void runtimeRenewAdminPassword() {
    issueAdminPassword();
}

void runtimeEnsureAdminPassword() {
    bool missing = true;
    if (g.mutex != nullptr && g.config != nullptr) {
        lock();
        missing = g.config->secrets().adminPassword[0] == '\0';
        unlock();
    }
    if (missing) {
        issueAdminPassword();
    }
}

bool runtimeCopyAdminPassword(char* out, size_t capacity) {
    if (out == nullptr || capacity < kAdminPasswordCapacity || g.mutex == nullptr || g.config == nullptr) {
        return false;
    }
    lock();
    std::strncpy(out, g.config->secrets().adminPassword, capacity - 1);
    out[capacity - 1] = '\0';
    const bool present = out[0] != '\0';
    unlock();
    return present;
}

RobotState runtimeRobotState() {
    if (g.mutex == nullptr || g.state == nullptr) {
        return RobotState::Boot;
    }
    lock();
    const RobotState state = g.state->state();
    unlock();
    return state;
}

bool runtimeCopyWifiPassword(uint8_t index, char* ssid, size_t ssidCapacity, char* password,
                             size_t passwordCapacity) {
    if (ssid == nullptr || password == nullptr || ssidCapacity < kSsidCapacity ||
        passwordCapacity < kWifiPasswordCapacity || g.mutex == nullptr || g.config == nullptr) {
        return false;
    }
    lock();
    if (index >= g.config->wifiNetworkCount()) {
        unlock();
        return false;
    }
    std::strncpy(ssid, g.config->config().wifi[index].ssid, ssidCapacity - 1);
    ssid[ssidCapacity - 1] = '\0';
    std::strncpy(password, g.config->secrets().wifiPasswords[index], passwordCapacity - 1);
    password[passwordCapacity - 1] = '\0';
    unlock();
    return ssid[0] != '\0';
}

uint8_t runtimeWifiFailCount() {
    if (g.mutex == nullptr || g.state == nullptr) {
        return 0;
    }
    lock();
    const uint8_t count = g.state->wifiFailCount();
    unlock();
    return count;
}

bool runtimeKnownWifi() {
    if (g.mutex == nullptr || g.config == nullptr) {
        return false;
    }
    lock();
    const bool known = g.config->wifiNetworkCount() > 0;
    unlock();
    return known;
}

void hardwarePoll() {
    while (Serial.available() > 0) {
        const char ch = static_cast<char>(Serial.read());
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            gLine[gLineLength] = '\0';
            gLineLength = 0;
            handleLine(gLine);
            std::memset(gLine, 0, sizeof(gLine));
            continue;
        }
        if (gLineLength + 1 < sizeof(gLine)) {
            gLine[gLineLength++] = ch;
        }
    }
}

}  // namespace dancing
