// Little Book: a branching story read on the panel - a "mini book" of short
// text, one simple picture per page and choices like yes/no, pick up, use.
//
// The story is a text file (a content pack, see core/pack.h): scenes, text,
// choices, and a picture named with @art. The engine wraps the text, pages it,
// tracks the bag of things picked up, and the choices that need them. The file
// format is documented in docs/stories.md; tools/story.py validates it and
// prints its size in minutes.
//
// Nothing is copied out of the file: a scene points into the pack's bytes, so
// the same code reads a story on the card and the built-in copy in flash.
#pragma once

#include <cstdint>

#include "core/minigame.h"

namespace tama {

// --- limits of a story, all enforced and reported by the parser and the tool --
constexpr uint8_t kStoryMaxScenes = 96;
constexpr uint8_t kStoryMaxChoices = 3;       // story choices per scene; "put it down" is extra
constexpr uint8_t kStoryMaxIdLength = 12;
constexpr uint8_t kStoryMaxArtLength = 10;
constexpr uint8_t kStoryMaxItemLength = 12;
constexpr uint8_t kStoryMaxItems = 8;         // the bag
constexpr uint8_t kStoryMaxTextLines = 6;     // source lines of text per scene
constexpr uint16_t kStoryMaxTextChars = 180;  // total characters of a scene's text
constexpr uint8_t kStoryChoiceChars = 14;     // a choice label, drawn at scale 2
constexpr uint8_t kStoryLineChars = 15;       // a wrapped text line at scale 2
constexpr uint8_t kStoryLinesPerPage = 4;
constexpr uint8_t kStoryMaxPages = 2;         // 8 wrapped lines

// The pictures a scene may name with @art. Drawn in code (story.cpp), so a
// story file carries only the name. tools/story.py reads this same list.
inline constexpr const char* kStoryArtNames[] = {"bedroom", "kitchen", "hall",   "window", "rain",
                                                "brother", "bag",     "school", "phone",  "garden"};
inline constexpr uint8_t kStoryArtCount = 10;

struct StoryChoice {
  const char* label = nullptr;
  uint8_t labelLength = 0;
  const char* target = nullptr;
  uint8_t targetLength = 0;
  const char* item = nullptr;   // required in the bag, or length 0 for none
  uint8_t itemLength = 0;
};

struct StoryScene {
  const char* id = nullptr;
  uint8_t idLength = 0;
  const char* art = nullptr;
  uint8_t artLength = 0;
  const char* take = nullptr;   // put in the bag when the scene opens
  uint8_t takeLength = 0;
  const char* text[kStoryMaxTextLines] = {};
  uint8_t textLength[kStoryMaxTextLines] = {};
  uint8_t textLineCount = 0;
  StoryChoice choices[kStoryMaxChoices];
  uint8_t choiceCount = 0;
};

struct Story {
  StoryScene scenes[kStoryMaxScenes];
  uint8_t sceneCount = 0;

  // Index of the scene with this id, or -1. Ids are unique (the parser refuses
  // a duplicate), so a linear search cannot be ambiguous.
  int16_t findScene(const char* id, uint8_t length) const;
  // True if the scene opens any choice at all: a scene with none is an ending.
  bool isEnding(uint8_t scene) const { return scene < sceneCount && scenes[scene].choiceCount == 0; }
};

// Parses a story. On failure returns false and points `error` at a fixed string
// saying what was wrong; `out` is left empty. The text must stay alive as long
// as the story is read - the scenes point into it.
bool parseStory(const char* text, uint32_t length, Story& out, const char** error);

// The picture for this @art name. Never draws nothing: an unknown name (which
// the parser already refuses) falls back to the bedroom.
void drawStoryArt(gfx::Canvas& c, int16_t y, const char* name, uint8_t length);

// The Little Book game, registered in minigame.cpp. One instance, like every
// other game.
Minigame* littleBookGame();

// Where a story lives on the card: the product layer reads it at game start
// and the built-in copy in flash is what plays when the card has none.
constexpr const char* kLittleBookPath = "/tama/stories/little-book.story";

}  // namespace tama
