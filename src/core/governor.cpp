#include "core/governor.h"

namespace tama {
namespace {

// Step down when the p99 has been over budget by this much in total - i.e. the
// frame time overrun has added up to half a second; step back up only after a
// much longer run comfortably under it. The gap is what stops it hunting
// between two levels.
constexpr uint32_t kStepDownAfterUs = 500000;    // 0.5 s of overrun
constexpr uint32_t kStepUpAfterUs = 10000000;    // 10 s
// The recovery threshold, as a fraction of the budget. It has been wrong twice,
// both times by being too low for where the device actually sits:
//   - 20 ms (the number in docs/architecture.md) was written for a 30 fps
//     design whose p99 would be ~10 ms. It is below this build's steady state,
//     so the governor would engage after any hiccup and never leave.
//   - 75% (25 ms of a 33.3 ms budget) is *exactly* this board's steady p99 of
//     24-25 ms, so a single 113 ms card write parked the device at 20 fps for
//     ever: p99 sat in the dead band, neither slow enough to step down nor
//     comfortable enough to step up.
// 90% leaves 3.3 ms of headroom below the budget, which is still a real gap,
// and the 0.5 s down / 10 s up asymmetry is what stops it hunting.
constexpr uint32_t kComfortableUs = kFrameBudgetUs * 9 / 10;
// The decision window is a count, not a duration: the last 128 frames. A
// duration is worse here because at 15 fps a 2 s window holds only 30 frames,
// and the 99th percentile of 30 samples IS the maximum - so every single hitch
// would drop quality, which is exactly what the governor exists to prevent.
// 128 frames is about 8.5 s at 15 fps.
constexpr uint16_t kWindowSamples = 128;
// Below this many samples p99 is not a percentile, it is the max. Do not act.
constexpr uint16_t kMinSamples = 64;

}  // namespace

void FrameGovernor::Histogram::clear() {
  for (uint8_t i = 0; i < kBuckets; ++i) bucket[i] = 0;
  count = 0;
}

void FrameGovernor::Histogram::add(uint32_t us) {
  uint32_t b = us / kBucketUs;
  if (b >= kBuckets) b = kBuckets - 1;   // saturating top bucket
  if (bucket[b] != 0xFFFF) ++bucket[b];
  if (count != 0xFFFFFFFFu) ++count;
}

uint32_t FrameGovernor::Histogram::percentileUs(uint8_t pct) const {
  if (count == 0) return 0;
  // Rank of the value we want, at least 1.
  uint32_t want = (count * pct + 99) / 100;
  if (want == 0) want = 1;
  uint32_t seen = 0;
  for (uint8_t i = 0; i < kBuckets; ++i) {
    seen += bucket[i];
    if (seen >= want) return (static_cast<uint32_t>(i) + 1) * kBucketUs;
  }
  return kBuckets * kBucketUs;
}

void FrameGovernor::reset() {
  life_.clear();
  recent_.clear();
  maxUs_ = 0;
  frames_ = 0;
  overBudget_ = 0;
  overHardLimit_ = 0;
  slowForUs_ = 0;
  fastForUs_ = 0;
  recentForUs_ = 0;
  lastP99Us_ = 0;
  warmup_ = 0;
  level_ = 0;
  lastSection_ = Section::None;
  culprit_ = Section::None;
}

void FrameGovernor::addFrame(uint32_t us) {
  if (warmup_ < warmupFrames_) {
    ++warmup_;
    return;
  }
  life_.add(us);
  if (recent_.count >= kWindowSamples) recent_.clear();
  recent_.add(us);
  ++frames_;
  if (us > maxUs_) {
    maxUs_ = us;
    // Whatever was running when the worst frame happened is the suspect.
    culprit_ = lastSection_;
  }
  if (us > kFrameBudgetUs) ++overBudget_;
  if (us > kFrameHardLimitUs) ++overHardLimit_;

  // Fewer than kMinSamples means p99 is just the max, so do not update the
  // estimate - but keep using the last good one, or the timers below stall for
  // 64 frames every time the window refills and recovery never completes.
  if (recent_.count >= kMinSamples) lastP99Us_ = recentP99Us();
  const uint32_t p99 = lastP99Us_;
  if (p99 == 0) return;

  if (p99 > kFrameBudgetUs) {
    // Accumulate the *excess*, not the frame: a burst of redraws during a screen
    // change is eight or ten frames of 40 ms, which is 0.4 s of wall time but
    // only 60 ms of overrun. Charging the whole frame made the governor step
    // down for a navigation burst and then sit at 20 fps for twenty seconds.
    slowForUs_ += us > kFrameBudgetUs ? us - kFrameBudgetUs : 0;
    fastForUs_ = 0;
  } else if (p99 < kComfortableUs) {
    // Charge the frame's *slot*, not the work it took. A frame occupies one
    // targetFrameUs() of wall time however little work it does, so this is what
    // makes kStepUpAfterUs mean the ten seconds it says. Charging the work made
    // recovery three times slower at the bottom of the ladder - the device sat at
    // 15 fps for half a minute after a burst, which is exactly the "it got stuck
    // slow" a player notices. Measured on the board: level 2 to 0 took 60 s with
    // the old arithmetic and no over-budget frames at all.
    fastForUs_ += targetFrameUs();
    slowForUs_ = 0;
  } else {
    // In between: neither better nor worse, so hold.
    slowForUs_ = 0;
    fastForUs_ = 0;
  }

  if (slowForUs_ >= kStepDownAfterUs && level_ < kMaxLevel) {
    ++level_;
    slowForUs_ = 0;
  }
  if (fastForUs_ >= kStepUpAfterUs && level_ > 0) {
    --level_;
    fastForUs_ = 0;
  }
}

uint32_t FrameGovernor::p50Us() const { return life_.percentileUs(50); }
uint32_t FrameGovernor::p99Us() const { return life_.percentileUs(99); }
uint32_t FrameGovernor::recentP99Us() const { return recent_.percentileUs(99); }

uint32_t FrameGovernor::targetFrameUs() const {
  // The frame interval the loop should hold, not the work budget. Level 0 is
  // 30 fps, which the measurements support: a typical frame is 13 ms and the
  // 99th percentile 23 ms, so a 33.3 ms slot is comfortable. The old 15 fps
  // pacing was set when every frame rewrote both panels in full (~30 ms of
  // bus); dirty rows halved that, so the remaining half of the slot was idle
  // time, and idle time is exactly what makes a minigame look choppy.
  switch (level_) {
    case 0: return 33300;   // 30 fps
    case 1: return 50000;   // 20 fps
    case 2: return 66000;   // 15 fps, animation off
    default: return 100000; // 10 fps, animation off
  }
}

}  // namespace tama
