#pragma once

#include <cstdint>

#include "animation/bop_motion.h"

// Bop to music. A host program follows the beat of what is playing and sends
// it with the serial `bop` op. The head nods to it; the request can add a
// neck sway or drumming hands. The bop shows only on the idle pose (animation
// `none`) of an awake robot. The `waiting` loop gives way to it: while a bop is
// asked for, an awake robot goes to the idle pose instead of waiting. Every
// other animation keeps the joints, and the bop does not count as activity,
// so the robot still falls asleep.

// The caller checks the values (bop::validBpm, bop::validAmount).
void bopRequest(const bop::Beat& beat);
// Fades the bop out.
void bopStop();

// True when a bop is asked for and the robot is free to show it. The
// `waiting` animation then gives way to the idle pose.
bool bopReplacesWaiting(uint32_t nowMs);

// The idle animation started: the joints are going back to rest.
void bopOnIdleStart();
// Called by the idle animation on every pass. True while the bop moves the
// robot, false when idle should behave as it does without a bop.
bool bopUpdateIdle(uint32_t nowMs);
// True when the bop moved the robot a moment ago.
bool bopMovedHead(uint32_t nowMs);
// True for a joint the bop is moving now. The others can go limp.
bool bopDrivesJoint(int index);
