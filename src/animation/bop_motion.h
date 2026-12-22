#pragma once

#include <cstdint>

// Timing of a bop that follows a beat sent by the host: a head nod, with an
// optional neck sway and optional drumming hands. No servos and no Arduino
// calls, so the native tests cover it. src/animation/bop.cpp moves the joints
// with it.

namespace bop {

constexpr float kMinBpm = 40.0f;
constexpr float kMaxBpm = 240.0f;
constexpr uint32_t kMaxNextBeatMs = 10000;

// The host repeats its request about once a second. With no request for this
// long the bop fades out, so a host that died leaves the plain idle pose.
constexpr uint32_t kRefreshTimeoutMs = 3000;
// Fade in and fade out of the bop.
constexpr uint32_t kFadeMs = 400;
// A sway or drum amount that changed during a bop moves this slowly: the
// time from 0 to 1. Slow, because it adds to the motion's own speed.
constexpr uint32_t kAmountFadeMs = 2000;
// How fast the bop follows a beat that moved (a new tempo or a correction).
constexpr uint32_t kPhaseLockMs = 250;
// Each motion gets smaller at fast tempos so no joint goes faster. This and
// kMaxCatchUp together stay under SERVO_MAX_SPEED_DEG_S.
constexpr float kMaxSpeedDegS = 90.0f;
// Share of its own speed the bop may gain or lose to get back on the beat.
constexpr float kMaxCatchUp = 0.5f;
// A stalled loop must not turn into one large step.
constexpr uint32_t kMaxStepMs = 100;
// The sway is left, middle, right, middle: one position on each beat.
constexpr uint8_t kSwayBeats = 4;
// A drumming hand rises for this share of the beat before its hit, then
// comes down for the rest of it.
constexpr float kDrumRise = 0.65f;

bool validBpm(float bpm);
// depth, sway and drum: 0..1.
bool validAmount(float amount);

// One request from the host.
struct Beat {
  float bpm = 120.0f;
  // A beat falls this long after the request, then every 60000 / bpm ms.
  uint32_t nextBeatMs = 0;
  // Nod: share of the way from rest to the head's lower limit.
  float depth = 0.0f;
  // Sway: share of the way from the middle to the neck's limit, each side.
  float sway = 0.0f;
  // Drumming: share of the hand's whole range it lifts off the desk.
  float drum = 0.0f;
};

// Degrees one -1..1 unit is on this robot, for each joint.
struct Scale {
  float head = 0.0f;
  float neck = 0.0f;
  float handLeft = 0.0f;
  float handRight = 0.0f;
};

// Where the joints are now, in -1..1 units.
struct Pose {
  // Offset from rest: 0 at rest, most negative (down) on the beat.
  float head = 0.0f;
  // Offset from the middle: positive on beat 0 of 4, negative on beat 2.
  float neck = 0.0f;
  // How far each hand is off the desk, 0 or more. The left hand lands on
  // even beats, the right hand on odd beats.
  float handLeft = 0.0f;
  float handRight = 0.0f;
  // False while that part of the bop is off: the joint is left alone.
  bool neckMoves = false;
  bool handsMove = false;
};

class Motion {
public:
  void set(const Beat& beat, uint32_t nowMs);
  // Fades out from where the bop is.
  void stop();
  // Back to rest at once. For when something else moved the joints.
  void rest();

  // True while a request is fresh.
  bool wanted(uint32_t nowMs) const;
  // True while there is a bop to play: wanted, or still fading out.
  bool running(uint32_t nowMs) const;
  // True before the fade in has started.
  bool atRest() const { return gain_ <= 0.0f; }

  // Advances to `nowMs`.
  Pose update(uint32_t nowMs, const Scale& scale);

private:
  bool requested_ = false;
  bool stepped_ = false;
  float periodMs_ = 500.0f;
  float depth_ = 0.0f;
  float swayAsked_ = 0.0f;
  float drumAsked_ = 0.0f;
  uint32_t anchorMs_ = 0;
  uint32_t lastSetMs_ = 0;
  uint32_t lastStepMs_ = 0;
  // Place inside the beat, 0..1, and which beat of the sway it is.
  float phase_ = 0.0f;
  uint8_t beat_ = 0;
  float gain_ = 0.0f;
  // Sway and drum amounts in use: they follow the asked ones without a jump.
  float sway_ = 0.0f;
  float drum_ = 0.0f;

  float beatPhase(uint32_t nowMs) const;
  void advance(float stepMs, uint32_t nowMs);
};

}  // namespace bop
