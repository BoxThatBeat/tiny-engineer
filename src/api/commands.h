#pragma once

#include <cstdint>

#include "animation.h"
#include "animation/bop_motion.h"
#include "settings/settings.h"

// Transport-agnostic command results. HTTP and serial adapters map these to their wire format.

struct ApiResult {
  bool ok = false;
  int code = 500;
  const char* error = nullptr;
};

ApiResult apiSetAnimation(const char* name);
ApiResult apiGetAnimation(AnimationId& out);
ApiResult apiFactoryReset();
// Checks the patch, saves it and applies what changed (extension pins, LCD,
// screen rotation, event sockets after a new token). The error text of a
// refusal stays valid until the next call.
ApiResult apiSaveSettings(const SettingsPatch& patch);

// name: audio | bell | screen | movement | led
ApiResult apiRunHardwareTest(const char* name);

// Joint index 0..SETTINGS_SERVO_COUNT-1, angle in degrees.
ApiResult apiMoveServo(int index, float angle);

// Bop to a beat: a head nod, with an optional neck sway and drumming hands.
// Shows only on the idle pose of an awake robot, and fades out when it is
// not repeated for 3 s. `nextBeatMs` is signed so a negative value can be
// refused. See src/animation/bop.h.
ApiResult apiBop(const bop::Beat& beat, int32_t nextBeatMs);
ApiResult apiBopStop();

// Center all joints, persist pose, hold PWM until reboot.
ApiResult apiParkServos();
