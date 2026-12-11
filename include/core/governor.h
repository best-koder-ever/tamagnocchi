// -----------------------------------------------------------------------------
// tamagnocchi — the frame governor
//
// One requirement outranks every feature: a frame never takes longer than
// 33.3 ms (docs/architecture.md section 16). The ledger keeps normal frames
// cheap; this protects the worst case, and if it engages habitually then the
// design is wrong, not the timing.
//
// Average frame rate is the wrong thing to measure - a build that averages
// 60 fps with a 40 ms hitch each second looks worse than a flat 25 fps, because
// the eye notices the hitch. So this reports and reacts to p99.
// -----------------------------------------------------------------------------
#pragma once

#include <stdint.h>

namespace tama {

// Which part of the frame wrote last. One store per section turns "it lagged"
// into "it lagged in SD", and guessing afterwards does not work.
enum class Section : uint8_t { None, Sd, SpiA, SpiB, Phys, Audio };

constexpr uint32_t kFrameBudgetUs = 33300;   // 30 fps
constexpr uint32_t kFrameHardLimitUs = 100000;  // not a quality step: a bug

// The bucket width, and why it is 1 ms rather than the 0.25 ms that
// docs/architecture.md specifies: 64 buckets of 0.25 ms only reach 16 ms, and
// 0.5 ms only reaches 32 ms - both stop short of the 33.3 ms budget, so a 40 ms
// frame would land in the saturating top bucket and be reported as 32 ms, i.e.
// "fine". That is a real bug this project had. 1 ms x 64 reaches 64 ms, past the
// budget, and 1 ms resolution is ample for deciding whether a frame is long.
constexpr uint32_t kBucketUs = 1000;
constexpr uint8_t kBuckets = 64;
static_assert(kBuckets * kBucketUs > kFrameBudgetUs, "the histogram must reach past the budget");

class FrameGovernor {
 public:
  void reset();

  // Frames to ignore after boot. The default skips the one-off full redraw; a
  // test that wants every frame counted sets it to 0.
  void setWarmup(uint8_t frames) { warmupFrames_ = frames; }

  // Call once per frame with that frame's total time.
  void addFrame(uint32_t us);

  // Percentiles over a recent window (used for decisions) and over the life of
  // the build (used for reporting). Resolution is one bucket.
  uint32_t p50Us() const;
  uint32_t p99Us() const;
  uint32_t maxUs() const { return maxUs_; }
  uint32_t frames() const { return frames_; }
  uint32_t overBudget() const { return overBudget_; }
  uint32_t overHardLimit() const { return overHardLimit_; }
  Section culprit() const { return culprit_; }
  Section lastSection() const { return lastSection_; }
  void markSection(Section s) { lastSection_ = s; }

  // Quality ladder, 0 (best) to kMaxLevel.
  static constexpr uint8_t kMaxLevel = 3;
  uint8_t level() const { return level_; }
  uint32_t targetFrameUs() const;   // how long a frame is allowed to take
  bool animate() const { return level_ < 2; }

 private:
  struct Histogram {
    uint16_t bucket[kBuckets] = {0};
    uint32_t count = 0;
    void clear();
    void add(uint32_t us);
    uint32_t percentileUs(uint8_t pct) const;
  };

  // Reporting uses the lifetime histogram (stable), decisions use the recent
  // window (so recovering from a bad spell is visible).
  uint32_t recentP99Us() const;

  Histogram life_;
  Histogram recent_;   // cleared each review, so "improving" is visible
  uint32_t maxUs_ = 0;
  uint32_t frames_ = 0;
  uint32_t overBudget_ = 0;
  uint32_t overHardLimit_ = 0;
  uint32_t slowForUs_ = 0;   // how long p99 has been over budget
  uint32_t fastForUs_ = 0;   // how long p99 has been comfortably under
  uint32_t recentForUs_ = 0;
  uint32_t lastP99Us_ = 0;   // most recent meaningful p99, so timers never stall
  uint8_t warmup_ = 0;       // frames ignored so far
  // The first frame redraws both panels in full (~64 ms) and that one-off would
  // otherwise sit in the window and drag the governor down for the first eight
  // seconds of every boot.
  uint8_t warmupFrames_ = 8;
  uint8_t level_ = 0;
  Section lastSection_ = Section::None;
  Section culprit_ = Section::None;
};

}  // namespace tama
