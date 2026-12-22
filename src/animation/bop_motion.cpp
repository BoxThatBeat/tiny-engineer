#include "animation/bop_motion.h"

#include <cmath>

namespace bop {

namespace {

constexpr float kPi = 3.14159265f;

// Fraction of a beat, 0 included and 1 not.
float wrapUnit(float value) {
  const float wrapped = value - floorf(value);
  return wrapped >= 1.0f ? 0.0f : wrapped;
}

float towards(float value, float target, float step) {
  if (value < target) {
    return value + step > target ? target : value + step;
  }
  return value - step < target ? target : value - step;
}

// `travel` units, cut down so the joint's fastest point stays at
// kMaxSpeedDegS. `speedPerTravel`: that point's speed in units per ms for a
// travel of one unit.
float capTravel(float travel, float speedPerTravel, float degPerUnit) {
  if (degPerUnit <= 0.0f) {
    return travel;
  }
  const float maxTravel = kMaxSpeedDegS / (1000.0f * speedPerTravel * degPerUnit);
  return travel > maxTravel ? maxTravel : travel;
}

// Height of a drumming hand through the beat before its hit: 0 at the start,
// 1 at kDrumRise, 0 again when the beat ends. It lands without speed, so the
// hand does not push into the desk.
float drumLift(float beatShare) {
  if (beatShare < kDrumRise) {
    return 0.5f * (1.0f - cosf(kPi * beatShare / kDrumRise));
  }
  return 0.5f * (1.0f + cosf(kPi * (beatShare - kDrumRise) / (1.0f - kDrumRise)));
}

}  // namespace

bool validBpm(float bpm) {
  return bpm >= kMinBpm && bpm <= kMaxBpm;
}

bool validAmount(float amount) {
  return amount >= 0.0f && amount <= 1.0f;
}

void Motion::set(const Beat& beat, uint32_t nowMs) {
  periodMs_ = 60000.0f / beat.bpm;
  depth_ = beat.depth;
  swayAsked_ = beat.sway;
  drumAsked_ = beat.drum;
  anchorMs_ = nowMs + beat.nextBeatMs;
  lastSetMs_ = nowMs;
  requested_ = true;
}

void Motion::stop() {
  requested_ = false;
}

void Motion::rest() {
  gain_ = 0.0f;
  stepped_ = false;
}

bool Motion::wanted(uint32_t nowMs) const {
  return requested_ && (nowMs - lastSetMs_) < kRefreshTimeoutMs;
}

bool Motion::running(uint32_t nowMs) const {
  return wanted(nowMs) || gain_ > 0.0f;
}

float Motion::beatPhase(uint32_t nowMs) const {
  // Signed, so a beat still to come gives a negative count.
  const int32_t sinceBeatMs = static_cast<int32_t>(nowMs - anchorMs_);
  return wrapUnit(static_cast<float>(sinceBeatMs) / periodMs_);
}

void Motion::advance(float stepMs, uint32_t nowMs) {
  const float beat = beatPhase(nowMs);

  if (gain_ <= 0.0f) {
    // Nothing shows yet, so the bop can start on the beat, with the sway and
    // drum amounts as asked.
    phase_ = beat;
    beat_ = 0;
    sway_ = swayAsked_;
    drum_ = drumAsked_;
    return;
  }

  const float ahead = stepMs / periodMs_;
  // Shortest way round to the beat, -0.5..0.5 of a beat.
  const float error = wrapUnit(beat - (phase_ + ahead) + 0.5f) - 0.5f;
  const float share = stepMs / static_cast<float>(kPhaseLockMs);
  float correction = error * (share > 1.0f ? 1.0f : share);
  // Catching up changes the bop's speed by half at most.
  const float limit = ahead * kMaxCatchUp;
  if (correction > limit) {
    correction = limit;
  } else if (correction < -limit) {
    correction = -limit;
  }

  // Count whole beats, so the sway and the hands keep their place.
  const float moved = phase_ + ahead + correction;
  const float whole = floorf(moved);
  phase_ = wrapUnit(moved);
  const int beats = static_cast<int>(beat_) + static_cast<int>(whole);
  beat_ = static_cast<uint8_t>(((beats % kSwayBeats) + kSwayBeats) % kSwayBeats);

  const float fade = stepMs / static_cast<float>(kAmountFadeMs);
  sway_ = towards(sway_, swayAsked_, fade);
  drum_ = towards(drum_, drumAsked_, fade);
}

Pose Motion::update(uint32_t nowMs, const Scale& scale) {
  uint32_t stepMs = stepped_ ? nowMs - lastStepMs_ : 0;
  if (stepMs > kMaxStepMs) {
    stepMs = kMaxStepMs;
  }
  lastStepMs_ = nowMs;
  stepped_ = true;

  const float step = static_cast<float>(stepMs);
  advance(step, nowMs);
  gain_ = towards(gain_, wanted(nowMs) ? 1.0f : 0.0f, step / static_cast<float>(kFadeMs));

  Pose pose;

  // Nod: down on the beat. Its fastest point moves at travel * pi per beat.
  const float nod = capTravel(depth_, kPi / periodMs_, scale.head);
  pose.head = -gain_ * nod * 0.5f * (1.0f + cosf(2.0f * kPi * phase_));

  // Sway: one side, the middle, the other side, the middle, a beat each.
  pose.neckMoves = gain_ > 0.0f && sway_ > 0.0f;
  if (pose.neckMoves) {
    const float cycleMs = periodMs_ * kSwayBeats;
    const float side = capTravel(sway_, 2.0f * kPi / cycleMs, scale.neck);
    const float turn = (static_cast<float>(beat_) + phase_) / kSwayBeats;
    pose.neck = gain_ * side * cosf(2.0f * kPi * turn);
  }

  // Drumming: each hand lifts through the beat before its own and lands on
  // it. The fall is the fast part.
  pose.handsMove = gain_ > 0.0f && drum_ > 0.0f;
  if (pose.handsMove) {
    const float fallMs = periodMs_ * (1.0f - kDrumRise);
    const float fallSpeed = 0.5f * kPi / fallMs;
    const bool oddBeat = (beat_ & 1U) != 0;
    // Full range is 2 units.
    const float lift = gain_ * 2.0f * drumLift(phase_);
    if (oddBeat) {
      pose.handLeft = lift * capTravel(drum_, 2.0f * fallSpeed, scale.handLeft);
    } else {
      pose.handRight = lift * capTravel(drum_, 2.0f * fallSpeed, scale.handRight);
    }
  }

  return pose;
}

}  // namespace bop
