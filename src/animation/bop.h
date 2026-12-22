#pragma once

#include <cstdint>

// Head bop to music. A host program follows the beat of what is playing and
// sends it with the serial `bop` op. The bop shows only on the idle pose
// (animation `none`) of an awake robot: every other animation keeps the head,
// and the bop does not count as activity, so the robot still falls asleep.

// A beat falls `nextBeatMs` from now, then every 60000 / bpm ms. `depth` 0..1
// is the share of the way from the rest pose to the head's lower limit. The
// caller checks the values (bop::validBpm, bop::validDepth).
void bopRequest(float bpm, uint32_t nextBeatMs, float depth);
// Fades the bop out.
void bopStop();

// The idle animation started: the head is going back to rest.
void bopOnIdleStart();
// Called by the idle animation on every pass. True while the bop moves the
// head, false when idle should behave as it does without a bop.
bool bopUpdateIdle(uint32_t nowMs);
// True when the bop moved the head a moment ago.
bool bopMovedHead(uint32_t nowMs);
