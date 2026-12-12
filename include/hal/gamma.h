// The two gamma tables, as data, with their sources named.
//
// The panel's gamma is the one place the two libraries disagree and no
// measurement here can settle it: this wiring has no read path from the
// ST7735, so the only instrument is a person's eyes. So both tables live here
// and the panel can be switched between them at run time (`V` over serial)
// rather than being reflashed to compare.
//
// Licensing note: the ST7735S Black Tab values come from
// displaylib_16bit_PICO, which is GPL-3.0. These are sixteen bytes of register
// data from the ST7735S datasheet's own example sequence, reproduced as data and
// attributed - no library code, header or structure is copied.
#pragma once

#include <cstdint>

namespace tama {
namespace hal {

enum class GammaProfile : uint8_t { Generic = 0, BlackTabTuned = 1 };

constexpr uint8_t kGammaEntries = 16;

// Adafruit's INITR_BLACKTAB path: the generic 7735R pair. This is what the
// project has run since the first panel lit up, so it is the default.
constexpr uint8_t kGammaGenericPos[kGammaEntries] = {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32,
                                                     0x29, 0x2D, 0x29, 0x25, 0x2B, 0x39,
                                                     0x00, 0x01, 0x03, 0x10};
constexpr uint8_t kGammaGenericNeg[kGammaEntries] = {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C,
                                                     0x29, 0x2D, 0x2E, 0x2E, 0x37, 0x3F,
                                                     0x00, 0x00, 0x02, 0x10};

// displaylib_16bit_PICO's ST7735S Black Tab pair, from its st7735.cpp Scmd().
constexpr uint8_t kGammaBlackTabPos[kGammaEntries] = {0x05, 0x1A, 0x0B, 0x15, 0x3D, 0x38,
                                                      0x2E, 0x30, 0x2D, 0x28, 0x30, 0x3B,
                                                      0x00, 0x01, 0x02, 0x10};
constexpr uint8_t kGammaBlackTabNeg[kGammaEntries] = {0x05, 0x1A, 0x0B, 0x15, 0x36, 0x2E,
                                                      0x28, 0x2B, 0x2B, 0x28, 0x30, 0x3B,
                                                      0x00, 0x01, 0x02, 0x10};

inline const char* gammaProfileName(GammaProfile profile) {
  return profile == GammaProfile::BlackTabTuned ? "blacktab" : "generic";
}

inline const uint8_t* gammaPositive(GammaProfile profile) {
  return profile == GammaProfile::BlackTabTuned ? kGammaBlackTabPos : kGammaGenericPos;
}

inline const uint8_t* gammaNegative(GammaProfile profile) {
  return profile == GammaProfile::BlackTabTuned ? kGammaBlackTabNeg : kGammaGenericNeg;
}

}  // namespace hal
}  // namespace tama
