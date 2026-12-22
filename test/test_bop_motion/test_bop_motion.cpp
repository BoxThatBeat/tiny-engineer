#include <unity.h>

#include <cmath>

#include "animation/bop_motion.h"

namespace {

constexpr float kDegPerUnit = 30.0f;
constexpr uint32_t kStepMs = 10;

// Runs the motion from `fromMs` up to `toMs` and returns the last offset.
float runTo(bop::Motion& motion, uint32_t fromMs, uint32_t toMs) {
  float offset = 0.0f;
  for (uint32_t t = fromMs; t <= toMs; t += kStepMs) {
    offset = motion.update(t, kDegPerUnit);
  }
  return offset;
}

}  // namespace

void test_validates_bpm_and_depth() {
  TEST_ASSERT_TRUE(bop::validBpm(40.0f));
  TEST_ASSERT_TRUE(bop::validBpm(240.0f));
  TEST_ASSERT_FALSE(bop::validBpm(39.0f));
  TEST_ASSERT_FALSE(bop::validBpm(241.0f));
  TEST_ASSERT_FALSE(bop::validBpm(NAN));
  TEST_ASSERT_TRUE(bop::validDepth(0.0f));
  TEST_ASSERT_TRUE(bop::validDepth(1.0f));
  TEST_ASSERT_FALSE(bop::validDepth(-0.1f));
  TEST_ASSERT_FALSE(bop::validDepth(1.1f));
  TEST_ASSERT_FALSE(bop::validDepth(NAN));
}

void test_rests_without_a_request() {
  bop::Motion motion;
  TEST_ASSERT_FALSE(motion.running(1000));
  TEST_ASSERT_TRUE(motion.atRest());
  TEST_ASSERT_EQUAL_FLOAT(0.0f, runTo(motion, 1000, 2000));
}

void test_down_on_the_beat_and_at_rest_between_beats() {
  bop::Motion motion;
  // 120 bpm: a beat every 500 ms, the first at t = 1000.
  motion.set(120.0f, 0, 0.2f, 1000);
  // Refresh as the host does, with the same beat grid.
  runTo(motion, 1000, 1990);
  motion.set(120.0f, 0, 0.2f, 2000);

  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, runTo(motion, 2000, 2500));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, runTo(motion, 2510, 2750));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, runTo(motion, 2760, 3000));
}

void test_next_beat_ms_places_the_beat() {
  bop::Motion motion;
  // First beat 200 ms after the request, then every 500 ms.
  motion.set(120.0f, 200, 0.2f, 1000);
  runTo(motion, 1000, 1990);
  motion.set(120.0f, 200, 0.2f, 2000);

  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, runTo(motion, 2000, 2200));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, runTo(motion, 2210, 2450));
}

void test_fades_in_from_rest() {
  bop::Motion motion;
  motion.set(120.0f, 0, 0.2f, 1000);

  float previous = 0.0f;
  for (uint32_t t = 1000; t <= 1000 + bop::kFadeMs; t += kStepMs) {
    const float offset = motion.update(t, kDegPerUnit);
    // No jump on the way in: 0.2 units is 6 deg, one step is far less.
    TEST_ASSERT_TRUE(fabsf(offset - previous) < 0.02f);
    TEST_ASSERT_TRUE(offset <= 0.0f);
    previous = offset;
  }
  TEST_ASSERT_FALSE(motion.atRest());
}

void test_fades_out_when_not_refreshed() {
  bop::Motion motion;
  motion.set(120.0f, 0, 0.2f, 1000);
  runTo(motion, 1000, 1000 + bop::kRefreshTimeoutMs - kStepMs);
  TEST_ASSERT_TRUE(motion.running(1000 + bop::kRefreshTimeoutMs - kStepMs));

  const uint32_t goneMs = 1000 + bop::kRefreshTimeoutMs + bop::kFadeMs + 2 * kStepMs;
  const float offset = runTo(motion, 1000 + bop::kRefreshTimeoutMs, goneMs);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, offset);
  TEST_ASSERT_TRUE(motion.atRest());
  TEST_ASSERT_FALSE(motion.running(goneMs));
}

void test_stop_fades_out() {
  bop::Motion motion;
  motion.set(120.0f, 0, 0.2f, 1000);
  runTo(motion, 1000, 2000);
  motion.stop();

  TEST_ASSERT_TRUE(motion.running(2010));
  const float offset = runTo(motion, 2010, 2010 + bop::kFadeMs + 2 * kStepMs);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, offset);
  TEST_ASSERT_FALSE(motion.running(2010 + bop::kFadeMs + 2 * kStepMs));
}

void test_rest_drops_the_nod_at_once() {
  bop::Motion motion;
  motion.set(120.0f, 0, 0.2f, 1000);
  runTo(motion, 1000, 2000);
  motion.rest();
  TEST_ASSERT_TRUE(motion.atRest());
  // Still wanted: it fades in again from rest.
  TEST_ASSERT_TRUE(motion.running(2010));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, motion.update(2010, kDegPerUnit));
}

void test_fast_tempo_gets_a_shallower_nod() {
  bop::Motion motion;
  // Full depth at 240 bpm would be 30 deg four times a second.
  motion.set(240.0f, 0, 1.0f, 1000);

  float previous = 0.0f;
  float deepest = 0.0f;
  float fastestDegS = 0.0f;
  for (uint32_t t = 1000; t <= 3000; t += kStepMs) {
    if (t == 2000) {
      motion.set(240.0f, 0, 1.0f, t);
    }
    const float offset = motion.update(t, kDegPerUnit);
    if (t > 1000 + bop::kFadeMs) {
      const float degS = fabsf(offset - previous) * kDegPerUnit * 1000.0f / kStepMs;
      fastestDegS = degS > fastestDegS ? degS : fastestDegS;
    }
    deepest = offset < deepest ? offset : deepest;
    previous = offset;
  }

  TEST_ASSERT_TRUE(deepest > -0.5f);
  TEST_ASSERT_TRUE(deepest < -0.1f);
  TEST_ASSERT_TRUE(fastestDegS <= bop::kMaxSpeedDegS * 1.05f);
}

void test_follows_a_moved_beat_without_a_jump() {
  bop::Motion motion;
  motion.set(120.0f, 0, 0.2f, 1000);
  float previous = runTo(motion, 1000, 2000);

  // Half a beat off, the largest change there is.
  motion.set(120.0f, 250, 0.2f, 2010);
  for (uint32_t t = 2010; t <= 4000; t += kStepMs) {
    if (t == 3010) {
      motion.set(120.0f, 250, 0.2f, t);
    }
    const float offset = motion.update(t, kDegPerUnit);
    TEST_ASSERT_TRUE(fabsf(offset - previous) < 0.02f);
    previous = offset;
  }

  // 4260 is a beat of the new grid (2260 + 4 * 500).
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -0.2f, runTo(motion, 4010, 4260));
}

void test_a_stalled_loop_is_one_small_step() {
  bop::Motion motion;
  motion.set(120.0f, 0, 0.2f, 1000);
  const float before = runTo(motion, 1000, 1100);
  // 2 s without an update, well inside the refresh timeout.
  const float after = motion.update(3100, kDegPerUnit);
  TEST_ASSERT_TRUE(fabsf(after - before) <= 0.2f);
  TEST_ASSERT_TRUE(after <= 0.0f && after >= -0.2f);
}

void test_millis_wrap() {
  bop::Motion motion;
  const uint32_t start = UINT32_MAX - 700;
  motion.set(120.0f, 0, 0.2f, start);

  float offset = 0.0f;
  for (uint32_t i = 0; i <= 150; i++) {
    offset = motion.update(start + i * kStepMs, kDegPerUnit);
  }
  // 1500 ms on, past the wrap: three beats after the first.
  TEST_ASSERT_TRUE(motion.running(start + 1500));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, offset);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_validates_bpm_and_depth);
  RUN_TEST(test_rests_without_a_request);
  RUN_TEST(test_down_on_the_beat_and_at_rest_between_beats);
  RUN_TEST(test_next_beat_ms_places_the_beat);
  RUN_TEST(test_fades_in_from_rest);
  RUN_TEST(test_fades_out_when_not_refreshed);
  RUN_TEST(test_stop_fades_out);
  RUN_TEST(test_rest_drops_the_nod_at_once);
  RUN_TEST(test_fast_tempo_gets_a_shallower_nod);
  RUN_TEST(test_follows_a_moved_beat_without_a_jump);
  RUN_TEST(test_a_stalled_loop_is_one_small_step);
  RUN_TEST(test_millis_wrap);
  return UNITY_END();
}
