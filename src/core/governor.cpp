#include "core/governor.h"

namespace tama {
namespace {

// Step down when p99 has been over budget for this long; step back up only after
// a much longer run comfortably under it. The gap is what stops it hunting
// between two levels.
constexpr uint32_t kStepDownAfterUs = 500000;    // 0.5 s
constexpr uint32_t kStepUpAfterUs = 10000000;    // 10 s
// The recovery threshold, as a fraction of the budget. docs/architecture.md
// says 20 ms, which was written for a 30 fps design whose p99 would be ~10 ms.
// Measured on this build the steady state is a 13 ms median and a 23 ms p99 -
// 69% of budget, entirely healthy - so a 20 ms threshold would leave the
// governor engaged forever after any hiccup. 75% of budget keeps a real gap
// below the 33.3 ms limit (1.33x) while still being reachable.
constexpr uint32_t kComfortableUs = kFrameBudgetUs * 3 / 4;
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
    slowForUs_ += us;
    fastForUs_ = 0;
  } else if (p99 < kComfortableUs) {
    fastForUs_ += us;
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
