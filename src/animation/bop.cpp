#include "animation/bop.h"

#include <Arduino.h>
#include <cmath>

#include "hardware/servo_wrapper.h"
#include "network/wifi_connect.h"
#include "pins.h"
#include "servos.h"
#include "sleep.h"

namespace {

// The idle pose (anim::parkNonePose): head and neck at mid, both hands down
// on the desk. The hand servos have opposite scales.
constexpr float kHeadRest = 0.0f;
constexpr float kNeckRest = 0.0f;
constexpr float kHandLeftRest = 1.0f;
constexpr float kHandRightRest = -1.0f;
constexpr uint32_t kMovedRecentlyMs = 200;

constexpr int kJoints[] = {SERVO_HEAD, SERVO_NECK, SERVO_HAND_LEFT, SERVO_HAND_RIGHT};

bop::Motion g_motion;
uint32_t g_lastStepMs = 0;
uint32_t g_lastMoveMs = 0;
bool g_moved = false;
bool g_neckDriven = false;
bool g_handsDriven = false;

// Asleep, parked for flashing, or in the setup wizard: the joints stay put.
bool jointsAreFree() {
  return !wifiProvisioningMode() &&
         !sleepAllowsWakeup() &&
         !servoOutputsHoldActive();
}

// The move into the idle pose, or a voice cue, still has one of the joints.
bool jointsAreBusy() {
  for (const int index : kJoints) {
    if (servoAt(index).isMoving() || servoAt(index).cueBusy()) {
      return true;
    }
  }
  return false;
}

float degPerUnit(int index) {
  return fabsf(servoNormToDeg(index, 0.0f) - servoNormToDeg(index, -1.0f));
}

void forgetDrivenJoints() {
  g_neckDriven = false;
  g_handsDriven = false;
}

}  // namespace

void bopRequest(const bop::Beat& beat) {
  g_motion.set(beat, millis());
}

void bopStop() {
  g_motion.stop();
}

bool bopReplacesWaiting(uint32_t nowMs) {
  return g_motion.wanted(nowMs) && jointsAreFree();
}

void bopOnIdleStart() {
  g_motion.rest();
  forgetDrivenJoints();
}

bool bopUpdateIdle(uint32_t nowMs) {
  if (!jointsAreFree()) {
    g_motion.rest();
    forgetDrivenJoints();
    return false;
  }

  if (!g_motion.running(nowMs)) {
    return false;
  }

  // Start from rest only.
  if (g_motion.atRest() && jointsAreBusy()) {
    return false;
  }

  if (nowMs - g_lastStepMs < static_cast<uint32_t>(SERVO_STEP_MS)) {
    return true;
  }
  g_lastStepMs = nowMs;

  bop::Scale scale;
  scale.head = degPerUnit(SERVO_HEAD);
  scale.neck = degPerUnit(SERVO_NECK);
  scale.handLeft = degPerUnit(SERVO_HAND_LEFT);
  scale.handRight = degPerUnit(SERVO_HAND_RIGHT);
  const bop::Pose pose = g_motion.update(nowMs, scale);

  servoAt(SERVO_HEAD).setNormPosition(kHeadRest + pose.head);

  // A part that is off leaves its joints alone, after one last write that
  // puts them back at rest.
  if (pose.neckMoves || g_neckDriven) {
    servoAt(SERVO_NECK).setNormPosition(kNeckRest + pose.neck);
    g_neckDriven = pose.neckMoves;
  }
  if (pose.handsMove || g_handsDriven) {
    // Up is towards min on the left hand and towards max on the right.
    servoAt(SERVO_HAND_LEFT).setNormPosition(kHandLeftRest - pose.handLeft);
    servoAt(SERVO_HAND_RIGHT).setNormPosition(kHandRightRest + pose.handRight);
    g_handsDriven = pose.handsMove;
  }

  g_lastMoveMs = nowMs;
  g_moved = true;
  return true;
}

bool bopMovedHead(uint32_t nowMs) {
  if (g_moved && nowMs - g_lastMoveMs >= kMovedRecentlyMs) {
    g_moved = false;
  }
  return g_moved;
}

bool bopDrivesJoint(int index) {
  switch (index) {
    case SERVO_HEAD:
      return true;
    case SERVO_NECK:
      return g_neckDriven;
    case SERVO_HAND_LEFT:
    case SERVO_HAND_RIGHT:
      return g_handsDriven;
    default:
      return false;
  }
}
