#include <unity.h>

#include <cmath>

#include "animation/bop_motion.h"

namespace {

constexpr float kDegPerUnit = 30.0f;
constexpr uint32_t kStepMs = 10;
constexpr bop::Scale kScale = {kDegPerUnit, kDegPerUnit, kDegPerUnit, kDegPerUnit};

bop::Beat beatOf(float bpm, uint32_t nextBeatMs, float depth, float sway = 0.0f, float drum = 0.0f) {
  bop::Beat beat;
  beat.bpm = bpm;
  beat.nextBeatMs = nextBeatMs;
  beat.depth = depth;
  beat.sway = sway;
  beat.drum = drum;
  return beat;
}

// Runs the motion from `fromMs` up to `toMs` and returns the last pose.
bop::Pose poseAt(bop::Motion& motion, uint32_t fromMs, uint32_t toMs) {
  bop::Pose pose;
  for (uint32_t t = fromMs; t <= toMs; t += kStepMs) {
    pose = motion.update(t, kScale);
  }
  return pose;
}

// The same, for the tests that look at the nod only.
float runTo(bop::Motion& motion, uint32_t fromMs, uint32_t toMs) {
  return poseAt(motion, fromMs, toMs).head;
}

// Runs a steady 120 bpm bop (a beat every 500 ms from t = 1000) up to `toMs`,
// refreshed every second as the host does.
bop::Pose steadyTo(bop::Motion& motion, const bop::Beat& beat, uint32_t toMs) {
  bop::Pose pose;
  for (uint32_t t = 1000; t <= toMs; t += kStepMs) {
    if (t % 1000 == 0) {
      motion.set(beat, t);
    }
    pose = motion.update(t, kScale);
  }
  return pose;
}

}  // namespace

void test_validates_bpm_and_depth() {
  TEST_ASSERT_TRUE(bop::validBpm(40.0f));
  TEST_ASSERT_TRUE(bop::validBpm(240.0f));
  TEST_ASSERT_FALSE(bop::validBpm(39.0f));
  TEST_ASSERT_FALSE(bop::validBpm(241.0f));
  TEST_ASSERT_FALSE(bop::validBpm(NAN));
  TEST_ASSERT_TRUE(bop::validAmount(0.0f));
  TEST_ASSERT_TRUE(bop::validAmount(1.0f));
  TEST_ASSERT_FALSE(bop::validAmount(-0.1f));
  TEST_ASSERT_FALSE(bop::validAmount(1.1f));
  TEST_ASSERT_FALSE(bop::validAmount(NAN));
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
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);
  // Refresh as the host does, with the same beat grid.
  runTo(motion, 1000, 1990);
  motion.set(beatOf(120.0f, 0, 0.2f), 2000);

  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, runTo(motion, 2000, 2500));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, runTo(motion, 2510, 2750));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, runTo(motion, 2760, 3000));
}

void test_next_beat_ms_places_the_beat() {
  bop::Motion motion;
  // First beat 200 ms after the request, then every 500 ms.
  motion.set(beatOf(120.0f, 200, 0.2f), 1000);
  runTo(motion, 1000, 1990);
  motion.set(beatOf(120.0f, 200, 0.2f), 2000);

  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, runTo(motion, 2000, 2200));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, runTo(motion, 2210, 2450));
}

void test_fades_in_from_rest() {
  bop::Motion motion;
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);

  float previous = 0.0f;
  for (uint32_t t = 1000; t <= 1000 + bop::kFadeMs; t += kStepMs) {
    const float offset = motion.update(t, kScale).head;
    // No jump on the way in: 0.2 units is 6 deg, one step is far less.
    TEST_ASSERT_TRUE(fabsf(offset - previous) < 0.02f);
    TEST_ASSERT_TRUE(offset <= 0.0f);
    previous = offset;
  }
  TEST_ASSERT_FALSE(motion.atRest());
}

void test_fades_out_when_not_refreshed() {
  bop::Motion motion;
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);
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
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);
  runTo(motion, 1000, 2000);
  motion.stop();

  TEST_ASSERT_TRUE(motion.running(2010));
  const float offset = runTo(motion, 2010, 2010 + bop::kFadeMs + 2 * kStepMs);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, offset);
  TEST_ASSERT_FALSE(motion.running(2010 + bop::kFadeMs + 2 * kStepMs));
}

void test_rest_drops_the_nod_at_once() {
  bop::Motion motion;
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);
  runTo(motion, 1000, 2000);
  motion.rest();
  TEST_ASSERT_TRUE(motion.atRest());
  // Still wanted: it fades in again from rest.
  TEST_ASSERT_TRUE(motion.running(2010));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, motion.update(2010, kScale).head);
}

void test_fast_tempo_gets_a_shallower_nod() {
  bop::Motion motion;
  // Full depth at 240 bpm would be 30 deg four times a second.
  motion.set(beatOf(240.0f, 0, 1.0f), 1000);

  float previous = 0.0f;
  float deepest = 0.0f;
  float fastestDegS = 0.0f;
  for (uint32_t t = 1000; t <= 3000; t += kStepMs) {
    if (t == 2000) {
      motion.set(beatOf(240.0f, 0, 1.0f), t);
    }
    const float offset = motion.update(t, kScale).head;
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
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);
  float previous = runTo(motion, 1000, 2000);

  // Half a beat off, the largest change there is.
  motion.set(beatOf(120.0f, 250, 0.2f), 2010);
  for (uint32_t t = 2010; t <= 4000; t += kStepMs) {
    if (t == 3010) {
      motion.set(beatOf(120.0f, 250, 0.2f), t);
    }
    const float offset = motion.update(t, kScale).head;
    TEST_ASSERT_TRUE(fabsf(offset - previous) < 0.02f);
    previous = offset;
  }

  // 4260 is a beat of the new grid (2260 + 4 * 500).
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -0.2f, runTo(motion, 4010, 4260));
}

void test_a_stalled_loop_is_one_small_step() {
  bop::Motion motion;
  motion.set(beatOf(120.0f, 0, 0.2f), 1000);
  const float before = runTo(motion, 1000, 1100);
  // 2 s without an update, well inside the refresh timeout.
  const float after = motion.update(3100, kScale).head;
  TEST_ASSERT_TRUE(fabsf(after - before) <= 0.2f);
  TEST_ASSERT_TRUE(after <= 0.0f && after >= -0.2f);
}

void test_millis_wrap() {
  bop::Motion motion;
  const uint32_t start = UINT32_MAX - 700;
  motion.set(beatOf(120.0f, 0, 0.2f), start);

  float offset = 0.0f;
  for (uint32_t i = 0; i <= 150; i++) {
    offset = motion.update(start + i * kStepMs, kScale).head;
  }
  // 1500 ms on, past the wrap: three beats after the first.
  TEST_ASSERT_TRUE(motion.running(start + 1500));
  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, offset);
}

void test_nod_alone_leaves_neck_and_hands() {
  bop::Motion motion;
  const bop::Pose pose = steadyTo(motion, beatOf(120.0f, 0, 0.2f), 3000);
  TEST_ASSERT_FALSE(pose.neckMoves);
  TEST_ASSERT_FALSE(pose.handsMove);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.neck);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.handLeft);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.handRight);
}

void test_sway_is_one_side_middle_other_side_middle() {
  const bop::Beat beat = beatOf(120.0f, 0, 0.2f, 0.3f);
  // The fade in is over by t = 2000. Beats: 1000 is beat 0, then 500 ms each.
  bop::Motion a;
  const bop::Pose side = steadyTo(a, beat, 3000);  // beat 4 = beat 0 again
  bop::Motion b;
  const bop::Pose middle = steadyTo(b, beat, 3500);  // beat 1
  bop::Motion c;
  const bop::Pose otherSide = steadyTo(c, beat, 4000);  // beat 2
  bop::Motion d;
  const bop::Pose middleAgain = steadyTo(d, beat, 4500);  // beat 3

  TEST_ASSERT_TRUE(side.neckMoves);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.3f, side.neck);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, middle.neck);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -0.3f, otherSide.neck);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, middleAgain.neck);
  // The nod goes on under the sway: down on every beat.
  TEST_ASSERT_FLOAT_WITHIN(0.005f, -0.2f, middle.head);
}

void test_drumming_hands_take_turns_and_land_on_the_beat() {
  const bop::Beat beat = beatOf(120.0f, 0, 0.2f, 0.0f, 0.1f);

  // On a beat both hands are on the desk.
  bop::Motion a;
  const bop::Pose onEven = steadyTo(a, beat, 3000);
  TEST_ASSERT_TRUE(onEven.handsMove);
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, onEven.handLeft);
  TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.0f, onEven.handRight);

  // Between an even beat and the odd one after it the right hand is up.
  // Its top is kDrumRise of the way: 3000 + 0.65 * 500 = 3325.
  bop::Motion b;
  const bop::Pose rightUp = steadyTo(b, beat, 3320);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, rightUp.handRight);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, rightUp.handLeft);

  // Then the left hand, before the next even beat.
  bop::Motion c;
  const bop::Pose leftUp = steadyTo(c, beat, 3820);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, leftUp.handLeft);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, leftUp.handRight);
}

void test_sway_and_drum_have_no_jumps_and_stay_under_the_speed_limit() {
  bop::Motion motion;
  // Far more than a fast tempo allows: the limit has to cut both down.
  const bop::Beat beat = beatOf(200.0f, 0, 0.2f, 1.0f, 1.0f);

  bop::Pose previous;
  float fastestDegS = 0.0f;
  for (uint32_t t = 1000; t <= 5000; t += kStepMs) {
    if (t % 1000 == 0) {
      motion.set(beat, t);
    }
    const bop::Pose pose = motion.update(t, kScale);
    TEST_ASSERT_TRUE(pose.handLeft >= 0.0f && pose.handRight >= 0.0f);
    if (t > 1000 + bop::kFadeMs) {
      const float moves[] = {
        fabsf(pose.neck - previous.neck),
        fabsf(pose.handLeft - previous.handLeft),
        fabsf(pose.handRight - previous.handRight),
      };
      for (const float move : moves) {
        const float degS = move * kDegPerUnit * 1000.0f / kStepMs;
        fastestDegS = degS > fastestDegS ? degS : fastestDegS;
      }
    }
    previous = pose;
  }
  TEST_ASSERT_TRUE(fastestDegS > 30.0f);
  TEST_ASSERT_TRUE(fastestDegS <= bop::kMaxSpeedDegS * 1.05f);
}

void test_sway_turned_off_glides_back_then_lets_go() {
  bop::Motion motion;
  steadyTo(motion, beatOf(120.0f, 0, 0.2f, 0.3f), 3000);

  // The host changes to a nod only while the neck is out at one side.
  bop::Pose previous = motion.update(3000, kScale);
  TEST_ASSERT_TRUE(previous.neck > 0.25f);
  motion.set(beatOf(120.0f, 0, 0.2f), 3000);
  // 0.3 of the amount fade, and a little more.
  for (uint32_t t = 3010; t <= 3000 + bop::kAmountFadeMs * 3 / 10 + 5 * kStepMs; t += kStepMs) {
    if (t == 4000) {
      motion.set(beatOf(120.0f, 0, 0.2f), t);
    }
    const bop::Pose pose = motion.update(t, kScale);
    TEST_ASSERT_TRUE(fabsf(pose.neck - previous.neck) < 0.02f);
    previous = pose;
  }
  TEST_ASSERT_FALSE(previous.neckMoves);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, previous.neck);
  // The nod itself went on.
  TEST_ASSERT_FALSE(motion.atRest());
}

void test_all_joints_come_back_to_rest_on_stop() {
  bop::Motion motion;
  steadyTo(motion, beatOf(120.0f, 0, 0.2f, 0.3f, 0.1f), 3320);
  motion.stop();
  const bop::Pose pose = poseAt(motion, 3330, 3330 + bop::kFadeMs + 2 * kStepMs);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.head);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.neck);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.handLeft);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, pose.handRight);
  TEST_ASSERT_FALSE(pose.neckMoves);
  TEST_ASSERT_FALSE(pose.handsMove);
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
  RUN_TEST(test_nod_alone_leaves_neck_and_hands);
  RUN_TEST(test_sway_is_one_side_middle_other_side_middle);
  RUN_TEST(test_drumming_hands_take_turns_and_land_on_the_beat);
  RUN_TEST(test_sway_and_drum_have_no_jumps_and_stay_under_the_speed_limit);
  RUN_TEST(test_sway_turned_off_glides_back_then_lets_go);
  RUN_TEST(test_all_joints_come_back_to_rest_on_stop);
  return UNITY_END();
}
