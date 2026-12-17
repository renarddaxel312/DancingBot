#pragma once

#include "config/types.hpp"

namespace dancing {

// Bras tendu = angle virtuel 0 = neutralPulseUs.
// L'angle servo de cette pose est 90°, et 20° sur le coude.
//
// servo = physicalNeutral + s * gearRatio * (virtual - virtualNeutral)
// pulse = neutralPulseUs + s * (virtual - virtualNeutral) * usParRadVirtuel
// s = -1 si le servo est monté à l'envers, sinon +1
// usParRadVirtuel = (maxPulseUs - minPulseUs) / (maxAngle - minAngle)

// MG996R : 500 µs = 0°, 2500 µs = 180°. 20° vaut 722 µs.
uint16_t servoRadToMg996PulseUs(float servoRad);
// Coude : bras tendu à 20° (722 µs), butée arrière à 0° (500 µs).
void applyElbowServoRange(JointConfig& joint);
// Poignet MG996 : 500 µs à 0°, 1500 µs au bras tendu (90°), 2500 µs à 180°.
void applyWristServoRange(JointConfig& joint);

float virtualToServoRad(const JointConfig& joint, float virtualRad);
uint16_t virtualToPulseUs(const JointConfig& joint, float virtualRad);
// Même droite que virtualToPulseUs, sans la butée de calibration.
// La valeur peut sortir de 400..2800 : c'est l'impulsion demandée, pas celle émise.
int virtualToPulseCount(const JointConfig& joint, float virtualRad);
// Impulsion de repos : hors butées de danse, bornée seulement à 400..2800 µs.
uint16_t virtualToPulseUsWide(const JointConfig& joint, float virtualRad);
bool virtualPulseOutsideCalibration(const JointConfig& joint, float virtualRad);
// Angle le plus proche dont l'impulsion tombe dans [minPulseUs, maxPulseUs].
float virtualInsideCalibration(const JointConfig& joint, float virtualRad);
float pulseUsToVirtual(const JointConfig& joint, uint16_t pulseUs);
float clampVirtual(const JointConfig& joint, float virtualRad);
uint16_t clampPulseUs(const JointConfig& joint, int pulseUs);
uint16_t pulseUsToTicks(uint16_t pulseUs);

enum class CalibrationCapture : uint8_t { Origin, Min, Max };

// Origin : l'impulsion mesurée devient l'image du bras tendu
// (90° servo, 20° sur le coude).
// Min / Max : butées électriques, qui doivent encadrer l'impulsion neutre.
bool captureCalibration(JointConfig& joint, CalibrationCapture what, uint16_t pulseUs);

}  // namespace dancing
