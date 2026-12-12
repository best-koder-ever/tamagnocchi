// The gamma tables, as data, with their sources named.
//
// The panel's gamma is the one place the two libraries disagree and no
// measurement here can settle it: this wiring has no read path from the
// ST7735, so the only instrument is a person's eyes. So the tables live here
// and the panel can be switched between them at run time (`V` over serial, or
// the action button on the calibration screen) rather than being reflashed.
//
// Four profiles, not two, because "blacktab looks the same as generic" has two
// very different causes and only one of them is worth keeping a setting for:
//
//   generic    Adafruit's INITR_BLACKTAB path - the 7735R pair. Default.
//   blacktab   displaylib_16bit_PICO's ST7735S-tuned pair. A few counts away
//              from generic on a 0-63 scale, so the difference is small by
//              construction.
//   linear     a straight ramp. Deliberately un-tuned and nowhere near either
//              tuned curve in the mid-tones, so it answers the only question
//              that matters: do these registers do anything on this panel?
//   dark       the same ramp at 60%. Second half of that test, from below.
//
// If `linear` changes nothing either, the clone is ignoring 0xE0/0xE1 and the
// setting should be deleted rather than left in the UI doing nothing.
//
// Licensing note: the ST7735S Black Tab values come from displaylib_16bit_PICO,
// which is GPL-3.0. These are sixteen bytes of register data taken from the
// ST7735S datasheet's own example sequence, reproduced as data and attributed -
// no library code, header or structure is copied.
#pragma once

#include <array>
#include <cstdint>

namespace tama {
namespace hal {

// The order is the cycle order, so it is also the persisted value.
enum class GammaProfile : uint8_t {
  Generic = 0,
  BlackTabTuned = 1,
  Linear = 2,
  Dark = 3,
};

constexpr uint8_t kGammaEntries = 16;
constexpr uint8_t kGammaProfileCount = 4;
// Each GMCTR entry is six bits; the top two are reserved on the ST7735S.
constexpr uint8_t kGammaMax = 0x3F;

using GammaTable = std::array<uint8_t, kGammaEntries>;

// Adafruit's INITR_BLACKTAB path: the generic 7735R pair. This is what the
// project has run since the first panel lit up, so it is the default.
constexpr GammaTable kGammaGenericPos = {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32,
                                         0x29, 0x2D, 0x29, 0x25, 0x2B, 0x39,
                                         0x00, 0x01, 0x03, 0x10};
constexpr GammaTable kGammaGenericNeg = {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C,
                                         0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F,
                                         0x00, 0x00, 0x02, 0x10};

// displaylib_16bit_PICO's ST7735S Black Tab pair, from its st7735.cpp Scmd().
constexpr GammaTable kGammaBlackTabPos = {0x05, 0x1A, 0x0B, 0x15, 0x3D, 0x38,
                                          0x2E, 0x30, 0x2D, 0x28, 0x30, 0x3B,
                                          0x00, 0x01, 0x02, 0x10};
constexpr GammaTable kGammaBlackTabNeg = {0x05, 0x1A, 0x0B, 0x15, 0x36, 0x2E,
                                          0x28, 0x2B, 0x2B, 0x28, 0x30, 0x3B,
                                          0x00, 0x01, 0x02, 0x10};

// A straight ramp across the full six bits. Both tables above start near zero,
// jump to 0x1C and dip again; this one climbs evenly, so the mid-tones land in
// completely different places and the difference is not a matter of taste.
// Spread across the whole 0..63 field, not 0..63 per entry: sixteen entries
// spanning 0 and 63 means fifteen gaps, and a ramp that multiplied by 63 each
// time would clamp to 63 at every step. That would look like a flat table and
// defeat the whole point of the control.
constexpr GammaTable gammaRamp(uint8_t scalePercent) {
  constexpr uint32_t kGaps = kGammaEntries - 1;
  GammaTable out{};
  for (uint8_t i = 0; i < kGammaEntries; ++i) {
    const uint32_t value = (kGammaMax * i * scalePercent + 50u * kGaps) / (100u * kGaps);
    out[i] = value > kGammaMax ? kGammaMax : static_cast<uint8_t>(value);
  }
  return out;
}

constexpr GammaTable kGammaLinearPos = gammaRamp(100);
constexpr GammaTable kGammaLinearNeg = gammaRamp(100);
constexpr GammaTable kGammaDarkPos = gammaRamp(60);
constexpr GammaTable kGammaDarkNeg = gammaRamp(60);

inline const char* gammaProfileName(GammaProfile profile) {
  switch (profile) {
    case GammaProfile::BlackTabTuned:
      return "blacktab";
    case GammaProfile::Linear:
      return "linear";
    case GammaProfile::Dark:
      return "dark";
    case GammaProfile::Generic:
    default:
      return "generic";
  }
}

// One sentence for the calibration screen, where the name alone does not say
// what to look for.
inline const char* gammaProfileNote(GammaProfile profile) {
  switch (profile) {
    case GammaProfile::BlackTabTuned:
      return "tuned, close";
    case GammaProfile::Linear:
      return "obvious change";
    case GammaProfile::Dark:
      return "mid-tones crush";
    case GammaProfile::Generic:
    default:
      return "default curve";
  }
}

inline const GammaTable& gammaPositive(GammaProfile profile) {
  switch (profile) {
    case GammaProfile::BlackTabTuned:
      return kGammaBlackTabPos;
    case GammaProfile::Linear:
      return kGammaLinearPos;
    case GammaProfile::Dark:
      return kGammaDarkPos;
    case GammaProfile::Generic:
    default:
      return kGammaGenericPos;
  }
}

inline const GammaTable& gammaNegative(GammaProfile profile) {
  switch (profile) {
    case GammaProfile::BlackTabTuned:
      return kGammaBlackTabNeg;
    case GammaProfile::Linear:
      return kGammaLinearNeg;
    case GammaProfile::Dark:
      return kGammaDarkNeg;
    case GammaProfile::Generic:
    default:
      return kGammaGenericNeg;
  }
}

inline uint8_t gammaIndex(GammaProfile profile) { return static_cast<uint8_t>(profile); }

// Anything out of range falls back to the default rather than aliasing onto a
// neighbouring profile: a corrupt config should not quietly pick `dark`.
inline GammaProfile gammaFromIndex(int index) {
  switch (index) {
    case 1:
      return GammaProfile::BlackTabTuned;
    case 2:
      return GammaProfile::Linear;
    case 3:
      return GammaProfile::Dark;
    default:
      return GammaProfile::Generic;
  }
}

inline GammaProfile nextGammaProfile(GammaProfile profile) {
  return gammaFromIndex((gammaIndex(profile) + 1) % kGammaProfileCount);
}

}  // namespace hal
}  // namespace tama
