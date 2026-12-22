#include "api/commands.h"

#include <Arduino.h>
#include <cstring>

#include "animation.h"
#include "animation/bop.h"
#include "audio/audio.h"
#include "display/oled.h"
#include "events/hub.h"
#include "extensions/ext_pins.h"
#include "extensions/lcd1602/lcd1602.h"
#include "hardware/i2c_health.h"

#include "hardware/pca9685_servos.h"
#include "hardware/rgb.h"
#include "hardware/servo_wrapper.h"
#include "network/wifi_connect.h"
#include "servos.h"
#include "settings/settings.h"

ApiResult apiSetAnimation(const char* name) {
  if (name == nullptr) {
    return {false, 400, "missing name"};
  }

  AnimationId id;
  if (!parseAnimationName(name, id)) {
    return {false, 400, "unknown animation"};
  }

  setAnimation(id);
  return {true, 200, nullptr};
}

ApiResult apiGetAnimation(AnimationId& out) {
  out = getAnimation();
  return {true, 200, nullptr};
}

ApiResult apiFactoryReset() {
  if (!factoryResetSettings()) {
    return {false, 500, "factory reset failed"};
  }
  extensionPinsApplyFromSettings();
  return {true, 200, nullptr};
}

ApiResult apiSaveSettings(const SettingsPatch& patch) {
  // Holds the message past the return; one request is handled at a time.
  static char message[96];

  const char* invalid = patch.invalidField();
  if (invalid == nullptr) {
    invalid = settingsMicPinPatchError(patch, settingsMicDataPin(), settingsMicPttPin());
  }
  if (invalid != nullptr) {
    snprintf(message, sizeof(message), "invalid %s", invalid);
    return {false, 400, message};
  }

  if (const char* setupStep = patch.setupOnlyStep();
      setupStep != nullptr && !wifiProvisioningMode()) {
    snprintf(message, sizeof(message), "%s setup only in AP mode", setupStep);
    return {false, 400, message};
  }

  if (const char* linkErr = settingsLinkModePatchDenied(
        patch.linkMode,
        settingsLinkMode(),
        settingsProvisioned(),
        wifiProvisioningMode()
      );
      linkErr != nullptr) {
    return {false, 400, linkErr};
  }

  // Compare before save — saveSettings updates the in-memory values.
  const bool tokenRotated = patch.accessToken != nullptr &&
                            patch.accessToken[0] != '\0' &&
                            strcmp(patch.accessToken, settingsAccessToken()) != 0;
  const bool lcdNeedsApply = lcd1602PatchNeedsApply(patch);

  if (settingsWouldPinConflict(patch, message, sizeof(message))) {
    return {false, 400, message};
  }

  if (!saveSettings(patch)) {
    return {false, 400, "save failed"};
  }

  if (tokenRotated) {
    eventsHubDisconnectAll();
  }

  if (patch.pushButton.has_value() || patch.pushButtonPin.has_value() ||
      patch.mic.has_value() || patch.micDataPin.has_value() || patch.micPttPin.has_value()) {
    extensionPinsApplyFromSettings();
  }

  if (lcdNeedsApply) {
    lcd1602ApplyFromSettings(&patch);
  }

  if (patch.oledRotate180) {
    applyOledRotation();
    restoreProvisioningOled();
  }

  return {true, 200, nullptr};
}

ApiResult apiRunHardwareTest(const char* name) {
  if (name == nullptr) {
    return {false, 400, "missing test"};
  }

  if (strcmp(name, "audio") == 0) {
    runSoundTest();
    showIdleScreen();
    return {true, 200, nullptr};
  }
  if (strcmp(name, "bell") == 0) {
    if (!playBell()) {
      showIdleScreen();
      return {false, 500, "bell playback failed"};
    }
    showIdleScreen();
    return {true, 200, nullptr};
  }
  if (strcmp(name, "screen") == 0) {
    runOledTest();
    showIdleScreen();
    return {true, 200, nullptr};
  }
  if (strcmp(name, "movement") == 0) {
    runServoTest();
    showIdleScreen();
    return {true, 200, nullptr};
  }
  if (strcmp(name, "led") == 0) {
    runRgbTest();
    setRgbForAnimation(getAnimation(), millis());
    showIdleScreen();
    return {true, 200, nullptr};
  }

  return {false, 400, "unknown test"};
}

ApiResult apiMoveServo(int index, float angle) {
  if (index < 0 || index >= static_cast<int>(SERVO_COUNT)) {
    return {false, 400, "invalid servo index"};
  }
  if (angle < 0.0f || angle > static_cast<float>(SETTINGS_SERVO_ANGLE_MAX)) {
    return {false, 400, "invalid servo angle"};
  }

  moveServoSmooth(index, angle);
  showIdleScreen();
  return {true, 200, nullptr};
}

ApiResult apiBop(const bop::Beat& beat, int32_t nextBeatMs) {
  if (!bop::validBpm(beat.bpm)) {
    return {false, 400, "invalid bpm"};
  }
  if (nextBeatMs < 0 || nextBeatMs > static_cast<int32_t>(bop::kMaxNextBeatMs)) {
    return {false, 400, "invalid next_beat_ms"};
  }
  if (!bop::validAmount(beat.depth)) {
    return {false, 400, "invalid depth"};
  }
  if (!bop::validAmount(beat.sway)) {
    return {false, 400, "invalid sway"};
  }
  if (!bop::validAmount(beat.drum)) {
    return {false, 400, "invalid drum"};
  }

  bop::Beat checked = beat;
  checked.nextBeatMs = static_cast<uint32_t>(nextBeatMs);
  bopRequest(checked);
  return {true, 200, nullptr};
}

ApiResult apiBopStop() {
  bopStop();
  return {true, 200, nullptr};
}

ApiResult apiParkServos() {
  // A faulted servo driver would skip the move's writes, while the move still
  // marks the centred pose for saving. Refuse before anything changes.
  if (!i2cServoDriverUp()) {
    return {false, 503, "servo driver down"};
  }

  setAnimationImmediately(AnimationId::None);
  servoCancelCues();
  ensureAllServoOutputs();
  centerAllServos();

  // The driver faulted during the move: the joints never got to mid, so
  // neither save that pose nor report a park.
  if (!i2cServoDriverUp()) {
    return {false, 503, "servo driver down"};
  }

  const bool poseSaved = flushServoPoseToNvs();
  setServoParkHoldUntilReboot(true);

  if (!poseSaved) {
    return {false, 400, "pose save failed"};
  }

  return {true, 200, nullptr};
}
