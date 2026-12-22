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

}  // namespace

bool validBpm(float bpm) {
  return bpm >= kMinBpm && bpm <= kMaxBpm;
}

bool validDepth(float depth) {
  return depth >= 0.0f && depth <= 1.0f;
}

void Motion::set(float bpm, uint32_t nextBeatMs, float depth, uint32_t nowMs) {
  periodMs_ = 60000.0f / bpm;
  depth_ = depth;
  anchorMs_ = nowMs + nextBeatMs;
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

float Motion::update(uint32_t nowMs, float degPerUnit) {
  uint32_t stepMs = stepped_ ? nowMs - lastStepMs_ : 0;
  if (stepMs > kMaxStepMs) {
    stepMs = kMaxStepMs;
  }
  lastStepMs_ = nowMs;
  stepped_ = true;

  const float step = static_cast<float>(stepMs);
  const float beat = beatPhase(nowMs);

  if (gain_ <= 0.0f) {
    // Nothing shows yet, so the nod can start on the beat.
    phase_ = beat;
  } else {
    const float advance = step / periodMs_;
    phase_ += advance;
    // Shortest way round to the beat, -0.5..0.5 of a beat.
    const float error = wrapUnit(beat - phase_ + 0.5f) - 0.5f;
    const float share = step / static_cast<float>(kPhaseLockMs);
    float correction = error * (share > 1.0f ? 1.0f : share);
    // Catching up changes the nod's speed by half at most.
    const float limit = advance * kMaxCatchUp;
    if (correction > limit) {
      correction = limit;
    } else if (correction < -limit) {
      correction = -limit;
    }
    phase_ = wrapUnit(phase_ + correction);
  }

  const float fade = step / static_cast<float>(kFadeMs);
  if (wanted(nowMs)) {
    gain_ = gain_ + fade > 1.0f ? 1.0f : gain_ + fade;
  } else {
    gain_ = gain_ - fade < 0.0f ? 0.0f : gain_ - fade;
  }

  // The fastest point of the nod moves at travel * pi * beats per second.
  float travel = depth_;
  if (degPerUnit > 0.0f) {
    const float maxTravel = kMaxSpeedDegS * periodMs_ / (1000.0f * kPi * degPerUnit);
    if (travel > maxTravel) {
      travel = maxTravel;
    }
  }

  return -gain_ * travel * 0.5f * (1.0f + cosf(2.0f * kPi * phase_));
}

}  // namespace bop
