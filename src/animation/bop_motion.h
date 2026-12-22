#pragma once

#include <cstdint>

// Timing of a head bop that follows a beat sent by the host. No servos and
// no Arduino calls, so the native tests cover it. src/animation/bop.cpp moves
// the head with it.

namespace bop {

constexpr float kMinBpm = 40.0f;
constexpr float kMaxBpm = 240.0f;
constexpr uint32_t kMaxNextBeatMs = 10000;

// The host repeats its request about once a second. With no request for this
// long the bop fades out, so a host that died leaves the plain idle pose.
constexpr uint32_t kRefreshTimeoutMs = 3000;
// Fade in and fade out of the nod.
constexpr uint32_t kFadeMs = 400;
// How fast the nod follows a beat that moved (a new tempo or a correction).
constexpr uint32_t kPhaseLockMs = 250;
// The nod gets shallower at fast tempos so the head never goes faster. This
// and kMaxCatchUp together stay under SERVO_MAX_SPEED_DEG_S.
constexpr float kMaxSpeedDegS = 90.0f;
// Share of its own speed the nod may gain or lose to get back on the beat.
constexpr float kMaxCatchUp = 0.5f;
// A stalled loop must not turn into one large step.
constexpr uint32_t kMaxStepMs = 100;

bool validBpm(float bpm);
bool validDepth(float depth);

class Motion {
public:
  // A beat falls `nextBeatMs` after `nowMs`, then every 60000 / bpm ms.
  // `depth` 0..1 is the share of the way from rest to the lower limit.
  void set(float bpm, uint32_t nextBeatMs, float depth, uint32_t nowMs);
  // Fades out from where the nod is.
  void stop();
  // Back to rest at once. For when something else moved the head.
  void rest();

  // True while a request is fresh.
  bool wanted(uint32_t nowMs) const;
  // True while there is a nod to play: wanted, or still fading out.
  bool running(uint32_t nowMs) const;
  // True before the fade in has started.
  bool atRest() const { return gain_ <= 0.0f; }

  // Advances to `nowMs`. Returns the head offset from rest in -1..1 units:
  // 0 at rest, most negative (down) on the beat. `degPerUnit` is how many
  // degrees one unit is on this robot.
  float update(uint32_t nowMs, float degPerUnit);

private:
  bool requested_ = false;
  bool stepped_ = false;
  float periodMs_ = 500.0f;
  float depth_ = 0.0f;
  uint32_t anchorMs_ = 0;
  uint32_t lastSetMs_ = 0;
  uint32_t lastStepMs_ = 0;
  float phase_ = 0.0f;
  float gain_ = 0.0f;

  float beatPhase(uint32_t nowMs) const;
};

}  // namespace bop
