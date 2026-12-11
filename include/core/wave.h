// The shapes a voice can make. Kept in its own header so the sound tables in
// core/sfx can name a shape without pulling in the mixer.
#pragma once

#include <stdint.h>

namespace tama {

enum class Wave : uint8_t {
  Square,    // hollow, the classic beep
  Pulse,     // 25 % duty: thinner, more "chip"
  Triangle,  // soft, good for a gentle chime
  Sine,      // roundest; the table is 64 entries
  Noise,     // hiss, for a faint or a hit
  Count,
};

}  // namespace tama
