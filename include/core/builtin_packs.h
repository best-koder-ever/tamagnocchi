// The content packs the firmware carries in flash: where each one belongs on
// the card, and the text to write there when the card has none. The game keeps
// the same copy as its fallback, so a card without the file still plays - the
// card copy exists to be edited.
#pragma once

#include <cstdint>

#include "core/builtin_centipede_levels.h"
#include "core/builtin_nineteen44_levels.h"
#include "core/builtin_story.h"
#include "core/millipe.h"
#include "core/nineteen44.h"
#include "core/story.h"

namespace tama {

struct BuiltinPack {
  const char* path;
  const char* text;
  uint32_t length;
};

inline constexpr BuiltinPack kBuiltinPacks[] = {
    {kLittleBookPath, kBuiltinStory, kBuiltinStoryLength},
    {kMillipeLevelsPath, kBuiltinCentipedeLevels, kBuiltinCentipedeLevelsLength},
    {kNineteen44LevelsPath, kBuiltinNineteen44Levels, kBuiltinNineteen44LevelsLength},
};
inline constexpr uint8_t kBuiltinPackCount = sizeof(kBuiltinPacks) / sizeof(kBuiltinPacks[0]);

}  // namespace tama
