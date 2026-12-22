#include "animation/bop.h"

#include <Arduino.h>
#include <cmath>

#include "animation/bop_motion.h"
#include "hardware/servo_wrapper.h"
#include "network/wifi_connect.h"
#include "pins.h"
#include "servos.h"
#include "sleep.h"

namespace {

// The idle pose keeps the head at mid (anim::parkNonePose).
constexpr float kRestNorm = 0.0f;
constexpr uint32_t kMovedRecentlyMs = 200;

bop::Motion g_motion;
uint32_t g_lastStepMs = 0;
uint32_t g_lastMoveMs = 0;
bool g_moved = false;

// Asleep, parked for flashing, or in the setup wizard: the head stays put.
bool headIsFree() {
  return !wifiProvisioningMode() &&
         !sleepAllowsWakeup() &&
         !servoOutputsHoldActive();
}

}  // namespace

void bopRequest(float bpm, uint32_t nextBeatMs, float depth) {
  g_motion.set(bpm, nextBeatMs, depth, millis());
}

void bopStop() {
  g_motion.stop();
}

void bopOnIdleStart() {
  g_motion.rest();
}

bool bopUpdateIdle(uint32_t nowMs) {
  if (!headIsFree()) {
    g_motion.rest();
    return false;
  }

  if (!g_motion.running(nowMs)) {
    return false;
  }

  ServoWrapper& head = servoAt(SERVO_HEAD);

  // Start from rest only: wait for the move into the idle pose, and for a
  // voice cue on the head, to end.
  if (g_motion.atRest() && (head.isMoving() || head.cueBusy())) {
    return false;
  }

  if (nowMs - g_lastStepMs < static_cast<uint32_t>(SERVO_STEP_MS)) {
    return true;
  }
  g_lastStepMs = nowMs;

  const float degPerUnit = fabsf(
    servoNormToDeg(SERVO_HEAD, kRestNorm) - servoNormToDeg(SERVO_HEAD, kRestNorm - 1.0f)
  );
  head.setNormPosition(kRestNorm + g_motion.update(nowMs, degPerUnit));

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
