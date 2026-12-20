// Little Book: the parser for the .story format, the ten vignettes drawn in
// code, and the game itself. See include/core/story.h for the design notes and
// docs/stories.md for the format a person writes.
#include "core/story.h"

#include <cstdio>
#include <cstring>

#include "core/builtin_story.h"
#include "core/pack.h"
#include "gfx/palette.h"
#include "gfx/sprite.h"

namespace tama {
namespace {

constexpr int8_t kStoryDeadzone = 40;

bool isSpace(char c) { return c == ' ' || c == '\t'; }

PackLine trimLine(const char* p, uint16_t n) {
  while (n > 0 && isSpace(*p)) {
    ++p;
    --n;
  }
  while (n > 0 && isSpace(p[n - 1])) --n;
  PackLine out;
  out.text = p;
  out.length = n;
  return out;
}

bool artKnown(const char* name, uint8_t length) {
  for (uint8_t i = 0; i < kStoryArtCount; ++i) {
    if (std::strlen(kStoryArtNames[i]) == length &&
        std::memcmp(kStoryArtNames[i], name, length) == 0) {
      return true;
    }
  }
  return false;
}

}  // namespace

int16_t Story::findScene(const char* id, uint8_t length) const {
  for (uint8_t i = 0; i < sceneCount; ++i) {
    if (scenes[i].idLength == length && std::memcmp(scenes[i].id, id, length) == 0) {
      return static_cast<int16_t>(i);
    }
  }
  return -1;
}

bool parseStory(const char* text, uint32_t length, Story& out, const char** error) {
  auto fail = [&](const char* why) {
    if (error != nullptr) *error = why;
    out = Story{};
    return false;
  };
  if (error != nullptr) *error = "";
  out = Story{};
  if (text == nullptr || length == 0) return fail("empty story");

  PackReader r(text, length);
  PackLine line;
  StoryScene* scene = nullptr;
  uint16_t textChars = 0;

  while (r.nextLine(line)) {
    // ":: id" opens a scene.
    if (line.length >= 2 && line.text[0] == ':' && line.text[1] == ':') {
      if (out.sceneCount >= kStoryMaxScenes) return fail("too many scenes (the limit is 96)");
      const PackLine id = trimLine(line.text + 2, static_cast<uint16_t>(line.length - 2));
      if (id.length == 0) return fail("a scene needs a name after ::");
      if (id.length > kStoryMaxIdLength) return fail("a scene name is longer than 12 characters");
      for (uint8_t i = 0; i < out.sceneCount; ++i) {
        if (out.scenes[i].idLength == id.length &&
            std::memcmp(out.scenes[i].id, id.text, id.length) == 0) {
          return fail("two scenes have the same name");
        }
      }
      scene = &out.scenes[out.sceneCount++];
      *scene = StoryScene{};
      scene->id = id.text;
      scene->idLength = id.length;
      textChars = 0;
      continue;
    }
    if (scene == nullptr) return fail("text before the first scene (start with :: start)");

    // "@art name" or "@take item".
    if (line.text[0] == '@') {
      PackWords w(line);
      PackLine key, value;
      w.next(key);
      if (!w.next(value)) {
        if (packEquals(key, "@art")) return fail("@art needs a picture name");
        if (packEquals(key, "@take")) return fail("@take needs an item name");
        return fail("unknown @ directive (only @art and @take exist)");
      }
      if (packEquals(key, "@art")) {
        if (value.length > kStoryMaxArtLength || !artKnown(value.text, value.length)) {
          return fail("unknown @art picture name (the list is in docs/stories.md)");
        }
        scene->art = value.text;
        scene->artLength = value.length;
      } else if (packEquals(key, "@take")) {
        if (value.length > kStoryMaxItemLength) {
          return fail("an item name is longer than 12 characters");
        }
        scene->take = value.text;
        scene->takeLength = value.length;
      } else {
        return fail("unknown @ directive (only @art and @take exist)");
      }
      continue;
    }

    // "- label [item] -> target" is a choice.
    if (line.text[0] == '-') {
      const char* p = line.text + 1;
      const char* end = line.text + line.length;
      const char* arrow = nullptr;
      for (const char* q = p; q + 1 < end; ++q) {
        if (q[0] == '-' && q[1] == '>') {
          arrow = q;
          break;
        }
      }
      if (arrow == nullptr) return fail("a choice needs -> and the scene it goes to");
      PackLine label = trimLine(p, static_cast<uint16_t>(arrow - p));
      const PackLine target = trimLine(arrow + 2, static_cast<uint16_t>(end - (arrow + 2)));
      if (label.length == 0) return fail("a choice needs words on it");
      if (target.length == 0) return fail("a choice needs a scene name after ->");
      if (target.length > kStoryMaxIdLength) {
        return fail("a choice's target is longer than 12 characters");
      }
      PackLine item;
      if (label.length >= 3 && label.text[label.length - 1] == ']') {
        int i = label.length - 2;
        while (i >= 0 && label.text[i] != '[') --i;
        if (i < 0) return fail("a [item] in a choice needs its [ as well");
        item = trimLine(label.text + i + 1,
                        static_cast<uint16_t>(label.length - 1 - (i + 1)));
        if (item.length == 0) return fail("the [item] in a choice is empty");
        if (item.length > kStoryMaxItemLength) {
          return fail("an item name is longer than 12 characters");
        }
        label = trimLine(label.text, static_cast<uint16_t>(i));
        if (label.length == 0) return fail("a choice needs words before its [item]");
      }
      if (label.length > kStoryChoiceChars) {
        return fail("a choice is longer than 14 characters (it is drawn big)");
      }
      if (scene->choiceCount >= kStoryMaxChoices) {
        return fail("more than 3 choices in one scene");
      }
      StoryChoice& ch = scene->choices[scene->choiceCount++];
      ch.label = label.text;
      ch.labelLength = label.length;
      ch.target = target.text;
      ch.targetLength = target.length;
      ch.item = item.text;
      ch.itemLength = item.length;
      continue;
    }

    // Anything else is a line of the scene's text.
    if (scene->textLineCount >= kStoryMaxTextLines) {
      return fail("more than 6 lines of text in one scene");
    }
    if (textChars + line.length > kStoryMaxTextChars) {
      return fail("a scene's text is longer than 180 characters");
    }
    textChars = static_cast<uint16_t>(textChars + line.length);
    scene->text[scene->textLineCount] = line.text;
    scene->textLength[scene->textLineCount] = line.length;
    ++scene->textLineCount;
  }

  if (out.sceneCount == 0) return fail("no scenes");
  for (uint8_t s = 0; s < out.sceneCount; ++s) {
    for (uint8_t j = 0; j < out.scenes[s].choiceCount; ++j) {
      const StoryChoice& ch = out.scenes[s].choices[j];
      if (out.findScene(ch.target, ch.targetLength) < 0) {
        return fail("a choice points at a scene that does not exist");
      }
    }
  }
  if (out.scenes[0].idLength != 5 || std::memcmp(out.scenes[0].id, "start", 5) != 0) {
    return fail("the first scene must be called start");
  }
  return true;
}

// --- the pictures ------------------------------------------------------------
namespace {

constexpr int16_t kArtHeight = 44;
using gfx::Canvas;
using gfx::kPico8;

// A small house/room sky, ground and wall helper set, so each vignette is a
// handful of rectangles rather than a pixel dump. They are 44 rows tall and
// drawn at y..y+43.
void artBedroom(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[1]);        // dark blue wall
  c.rect(0, y + 36, 128, 8, kPico8[4]);            // brown floor
  c.rect(82, y + 6, 32, 24, kPico8[7]);            // window frame
  c.rect(84, y + 8, 28, 20, kPico8[12]);           // sky
  c.rect(98, y + 8, 2, 20, kPico8[7]);             // mullion
  c.rect(84, y + 17, 28, 2, kPico8[7]);
  c.rect(4, y + 22, 4, 20, kPico8[4]);             // headboard
  c.rect(8, y + 30, 52, 10, kPico8[14]);           // pink blanket
  c.rect(8, y + 25, 18, 6, kPico8[7]);             // pillow
  c.rect(62, y + 6, 3, 14, kPico8[5]);             // lamp stand
  c.rect(56, y + 2, 15, 6, kPico8[10]);            // lamp
}

void artKitchen(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[5]);        // dark grey wall
  for (int16_t x = 0; x < 128; x += 16) c.rect(x, y, 1, 28, kPico8[6]);   // tiles
  for (int16_t yy = 0; yy < 28; yy += 10) c.rect(0, y + yy, 128, 1, kPico8[6]);
  c.rect(0, y + 28, 128, 16, kPico8[4]);           // counter
  c.rect(0, y + 28, 128, 2, kPico8[7]);            // counter edge
  c.rect(30, y + 18, 14, 10, kPico8[6]);           // toaster
  c.rect(32, y + 17, 10, 2, kPico8[9]);            // toast glowing
  c.rect(96, y + 10, 26, 20, kPico8[7]);           // window frame
  c.rect(98, y + 12, 22, 16, kPico8[12]);          // sky
}

void artHall(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[2]);        // dark purple wall
  c.rect(0, y + 38, 128, 6, kPico8[5]);            // floor
  c.rect(44, y + 8, 40, 32, kPico8[4]);            // door
  c.rect(44, y + 8, 40, 2, kPico8[7]);             // frame
  c.rect(44, y + 8, 2, 32, kPico8[7]);
  c.rect(78, y + 24, 3, 3, kPico8[10]);            // knob
  c.rect(12, y + 10, 6, 12, kPico8[8]);            // red coat
  c.rect(10, y + 6, 10, 4, kPico8[4]);             // its hook
  c.rect(98, y + 12, 16, 18, kPico8[12]);          // mirror
}

void artWindow(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[4]);        // wooden frame
  c.rect(6, y + 6, 116, 32, kPico8[12]);           // sky
  c.rect(82, y + 10, 14, 14, kPico8[10]);          // sun
  c.rect(88, y + 8, 2, 18, kPico8[10]);
  c.rect(80, y + 16, 18, 2, kPico8[10]);
  c.rect(20, y + 12, 28, 6, kPico8[7]);            // a cloud
  c.rect(26, y + 9, 16, 6, kPico8[7]);
  c.rect(6, y + 30, 116, 8, kPico8[11]);           // a green field
  c.rect(64, y + 6, 2, 32, kPico8[4]);             // mullion
}

void artRain(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[1]);        // dark blue sky
  c.rect(8, y + 2, 48, 8, kPico8[5]);              // cloud
  c.rect(58, y + 4, 44, 8, kPico8[5]);
  c.rect(96, y + 2, 28, 6, kPico8[5]);
  for (int16_t i = 0; i < 9; ++i) {                // rain streaks
    const int16_t x = static_cast<int16_t>(8 + i * 14);
    c.rect(x, y + 16, 1, 6, kPico8[12]);
    c.rect(static_cast<int16_t>(x + 6), y + 26, 1, 6, kPico8[12]);
  }
  c.rect(0, y + 38, 128, 6, kPico8[5]);            // wet pavement
}

void artBrother(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[2]);        // wall
  c.rect(0, y + 38, 128, 6, kPico8[4]);            // floor
  // A small boy: head, hair, body, legs.
  c.rect(52, y + 6, 24, 16, kPico8[15]);           // head
  c.rect(50, y + 2, 28, 6, kPico8[4]);             // hair
  c.rect(58, y + 12, 3, 3, kPico8[1]);             // eyes
  c.rect(66, y + 12, 3, 3, kPico8[1]);
  c.rect(50, y + 22, 28, 12, kPico8[12]);          // blue shirt
  c.rect(52, y + 34, 8, 6, kPico8[5]);             // legs
  c.rect(68, y + 34, 8, 6, kPico8[5]);
  c.rect(104, y + 14, 14, 10, kPico8[8]);          // a red toy on the floor
}

void artBag(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[1]);        // wall
  c.rect(0, y + 38, 128, 6, kPico8[4]);            // floor
  c.rect(44, y + 18, 40, 22, kPico8[8]);           // school bag
  c.rect(44, y + 16, 40, 6, kPico8[15]);           // flap
  c.rect(60, y + 24, 8, 6, kPico8[10]);            // buckle
  c.rect(52, y + 6, 4, 12, kPico8[2]);             // straps
  c.rect(72, y + 6, 4, 12, kPico8[2]);
  c.rect(100, y + 20, 16, 18, kPico8[12]);         // a book on the floor
}

void artSchool(Canvas& c, int16_t y) {
  c.rect(0, y, 128, 20, kPico8[12]);               // sky
  c.rect(0, y + 34, 128, 10, kPico8[11]);          // grass
  c.rect(16, y + 16, 96, 20, kPico8[4]);           // brick building
  c.rect(16, y + 14, 96, 3, kPico8[8]);            // roof
  for (int16_t i = 0; i < 5; ++i) {                // windows
    c.rect(static_cast<int16_t>(22 + i * 18), y + 20, 10, 8, kPico8[10]);
  }
  c.rect(58, y + 28, 12, 8, kPico8[8]);            // door
}

void artPhone(Canvas& c, int16_t y) {
  c.rect(0, y, 128, kArtHeight, kPico8[0]);        // dark
  c.rect(44, y + 4, 40, 38, kPico8[6]);            // phone body
  c.rect(48, y + 8, 32, 26, kPico8[12]);           // screen
  c.rect(52, y + 12, 20, 4, kPico8[7]);            // a message
  c.rect(52, y + 18, 24, 4, kPico8[7]);
  c.rect(52, y + 24, 14, 4, kPico8[7]);
  c.rect(60, y + 36, 8, 3, kPico8[5]);             // home button
}

void artGarden(Canvas& c, int16_t y) {
  c.rect(0, y, 128, 18, kPico8[12]);               // sky
  c.rect(0, y + 18, 128, 26, kPico8[11]);          // grass
  c.rect(84, y + 10, 8, 30, kPico8[4]);            // trunk
  c.rect(70, y + 4, 36, 14, kPico8[3]);            // canopy
  c.rect(74, y + 2, 28, 8, kPico8[11]);
  for (int16_t i = 0; i < 5; ++i) {                // flowers
    const int16_t x = static_cast<int16_t>(10 + i * 14);
    c.rect(x, y + 30, 3, 3, i % 2 ? kPico8[14] : kPico8[10]);
    c.rect(static_cast<int16_t>(x + 1), y + 33, 1, 5, kPico8[3]);
  }
}

}  // namespace

void drawStoryArt(gfx::Canvas& c, int16_t y, const char* name, uint8_t length) {
  if (name == nullptr || length == 0) {
    c.rect(0, y, 128, kArtHeight, kPico8[1]);
    return;
  }
  auto is = [&](const char* art) {
    return std::strlen(art) == length && std::memcmp(art, name, length) == 0;
  };
  if (is("bedroom")) artBedroom(c, y);
  else if (is("kitchen")) artKitchen(c, y);
  else if (is("hall")) artHall(c, y);
  else if (is("window")) artWindow(c, y);
  else if (is("rain")) artRain(c, y);
  else if (is("brother")) artBrother(c, y);
  else if (is("bag")) artBag(c, y);
  else if (is("school")) artSchool(c, y);
  else if (is("phone")) artPhone(c, y);
  else if (is("garden")) artGarden(c, y);
  else artBedroom(c, y);
}

// --- the game -----------------------------------------------------------------
namespace {

// Greedy word wrap of a scene's text into lines of at most kStoryLineChars.
// Returns the number of lines written (never more than the two pages the
// layout has room for).
uint8_t wrapScene(const StoryScene& s, char lines[kStoryMaxPages * kStoryLinesPerPage][kStoryLineChars + 1]) {
  constexpr uint8_t kMaxLines = kStoryMaxPages * kStoryLinesPerPage;
  uint8_t count = 0;
  char cur[kStoryLineChars + 1];
  uint8_t curLen = 0;
  auto flush = [&]() {
    if (curLen == 0) return;
    if (count < kMaxLines) {
      std::memcpy(lines[count], cur, curLen);
      lines[count][curLen] = '\0';
      ++count;
    }
    curLen = 0;
  };
  for (uint8_t li = 0; li < s.textLineCount; ++li) {
    const char* p = s.text[li];
    const uint16_t n = s.textLength[li];
    uint16_t i = 0;
    while (i < n) {
      while (i < n && p[i] == ' ') ++i;
      uint16_t w0 = i;
      while (i < n && p[i] != ' ') ++i;
      uint16_t wl = static_cast<uint16_t>(i - w0);
      while (wl > 0) {
        // Signed on purpose: a full line leaves no room at all, and a uint8_t
        // would wrap a negative room into 255 and write straight past `cur`.
        const int room = kStoryLineChars - curLen - (curLen > 0 ? 1 : 0);
        if (static_cast<int>(wl) <= room) {
          if (curLen > 0) cur[curLen++] = ' ';
          std::memcpy(cur + curLen, p + w0, wl);
          curLen = static_cast<uint8_t>(curLen + wl);
          break;
        }
        if (curLen == 0) {
          // a word longer than a whole line is cut, not dropped
          std::memcpy(cur, p + w0, kStoryLineChars);
          curLen = kStoryLineChars;
          w0 = static_cast<uint16_t>(w0 + kStoryLineChars);
          wl = static_cast<uint16_t>(wl - kStoryLineChars);
          flush();
        } else {
          flush();
        }
      }
    }
  }
  flush();
  return count;
}

}  // namespace

class LittleBook : public Minigame {
 public:
  const char* name() const override { return "Little Book"; }
  const char* hint() const override { return "read the story"; }
  const char* controlHint() const override { return "stick picks, button next"; }
  const char* packPath() const override { return kLittleBookPath; }

  void setPack(const char* text, uint32_t length) override {
    packBroken_ = false;
    bool ok = false;
    if (text != nullptr) {
      const char* err = "";
      ok = parseStory(text, length, story_, &err);
      packBroken_ = !ok;
    }
    if (!ok) parseStory(kBuiltinStory, kBuiltinStoryLength, story_, nullptr);
    restart();
  }

  void reset(uint32_t seed) override {
    (void)seed;
    // Start from the built-in copy: the card's story arrives a moment later
    // (setPack), and until then nothing may point into the comic buffer that
    // the card's files share.
    packBroken_ = false;
    parseStory(kBuiltinStory, kBuiltinStoryLength, story_, nullptr);
    restart();
  }

  void update(const Input& in, float dtSeconds) override {
    anim_ += dtSeconds;
    if (finished_ || story_.sceneCount == 0) return;
    const int8_t dir = in.y <= -kStoryDeadzone ? 1 : (in.y >= kStoryDeadzone ? -1 : 0);
    if (dir != 0 && dir != lastDir_ && atChoices() && visible_ > 1) {
      cursor_ = static_cast<uint8_t>((cursor_ + dir + visible_) % visible_);
    }
    lastDir_ = dir;
    // The edge is taken from the button being down, not from the `pressed` flag:
    // a latched (held) button from the review's slow-hand model still means one
    // press, and a one-frame `pressed` also reads as the first frame of a hold.
    const bool down = in.button || in.pressed;
    const bool press = down && !buttonDown_;
    buttonDown_ = down;
    if (!press) return;
    if (page_ + 1 < pageCount_) {
      ++page_;
      return;
    }
    const uint8_t pick = visibleChoice_[cursor_];
    if (pick == 0xFF) {
      finished_ = true;
      return;
    }
    const StoryChoice& ch = story_.scenes[scene_].choices[pick];
    const int16_t target = story_.findScene(ch.target, ch.targetLength);
    if (target >= 0) openScene(static_cast<uint8_t>(target), false);
  }

  void draw(gfx::Canvas& c) const override {
    using namespace gfx;
    c.fill(kBlack);
    if (story_.sceneCount == 0) return;
    const StoryScene& s = story_.scenes[scene_];

    // HUD: the title on the left, the score on the right. The score moves when
    // a new scene opens, which is the top band's only change.
    drawText(c, "Little Book", 4, 4, kWhite, 1);
    char num[8];
    std::snprintf(num, sizeof num, "%u", static_cast<unsigned>(score_));
    drawText(c, num, static_cast<int16_t>(kPanelWidth - 4 - textWidth(num, 1)), 4, kPico8[10], 1);

    drawStoryArt(c, kArtY, s.art, s.artLength);

    // The scene's text, this page of it, at the size a sentence needs.
    const uint8_t first = static_cast<uint8_t>(page_ * kStoryLinesPerPage);
    uint8_t last = static_cast<uint8_t>(first + kStoryLinesPerPage);
    if (last > lineCount_) last = lineCount_;
    for (uint8_t i = first; i < last; ++i) {
      drawText(c, lines_[i], 4, static_cast<int16_t>(kTextY + (i - first) * kLinePitch), kWhite, 2);
    }

    if (atChoices()) {
      for (uint8_t row = 0; row < visible_; ++row) {
        const bool sel = row == cursor_;
        const int16_t y = static_cast<int16_t>(kChoiceY + row * kChoicePitch);
        if (sel) {
          drawText(c, ">", 2, static_cast<int16_t>(y + bounce()), kPico8[10], 2);
        }
        // A label is a view into the story text, not a C string: copy it out to
        // draw it.
        char labelBuf[kStoryChoiceChars + 1] = {};
        const uint8_t pick = visibleChoice_[row];
        if (pick == 0xFF) {
          std::memcpy(labelBuf, "Put it down", 11);
        } else {
          const StoryChoice& ch = s.choices[pick];
          std::memcpy(labelBuf, ch.label, ch.labelLength);
        }
        drawText(c, labelBuf, 12, y, sel ? kPico8[10] : kPico8[6], 2);
      }
    } else {
      // More text below: a little arrow that bobs so the page is never dead still.
      drawDownArrow(c, 112, static_cast<int16_t>(kArrowY + bounce()), kPico8[10]);
    }

    if (endingShown_) {
      drawTextCentred(c, "The End", 64, 150, kPico8[10], 1);
    } else if (packBroken_ && page_ == 0) {
      drawTextCentred(c, "story broken", 64, 150, kPico8[9], 1);
    }
  }

  bool finished() const override { return finished_; }
  uint32_t score() const override { return score_; }
  Reaction reaction() const override {
    return endingShown_ ? Reaction::Cheering : Reaction::Neutral;
  }

  bool demoInput(Input& out) const override {
    out = Input{};
    if (finished_ || story_.sceneCount == 0) return false;
    // Hold every action for three frames: the review's hand model latches the
    // buttons once every few frames, and a one-frame pulse can fall between two
    // latches and never reach the game at all.
    if (actionLeft_ > 0) {
      --actionLeft_;
      out.button = actionButton_;
      out.y = actionY_;
      return true;
    }
    if (++autoWait_ < kAutoFrames) return true;
    autoWait_ = 0;
    if (page_ + 1 < pageCount_) {
      return act(out, true, 0);
    }
    // The plan points at the choice on the shortest way to an ending; when it is
    // not on this page (an item is still missing), the way out is the last row.
    uint8_t targetRow = static_cast<uint8_t>(visible_ - 1);
    if (scene_ < story_.sceneCount && plan_[scene_] >= 0) {
      for (uint8_t row = 0; row + 1 < visible_; ++row) {
        if (visibleChoice_[row] == static_cast<uint8_t>(plan_[scene_])) {
          targetRow = row;
          break;
        }
      }
    }
    if (cursor_ != targetRow) {
      return act(out, false, targetRow > cursor_ ? static_cast<int8_t>(-100)
                                                 : static_cast<int8_t>(100));
    }
    return act(out, true, 0);
  }

 private:
  static constexpr int16_t kArtY = 14;
  static constexpr int16_t kTextY = 62;
  static constexpr int16_t kLinePitch = 12;
  static constexpr int16_t kChoiceY = 112;
  static constexpr int16_t kChoicePitch = 12;
  static constexpr int16_t kArrowY = 100;
  static constexpr uint8_t kAutoFrames = 30;   // one action a second at 30 fps

  bool atChoices() const { return page_ + 1 >= pageCount_; }

  // Start an action that lasts three frames (this one and the two after it).
  bool act(Input& out, bool button, int8_t y) const {
    actionButton_ = button;
    actionY_ = y;
    actionLeft_ = 2;
    out.button = button;
    out.y = y;
    out.pressed = button;
    return true;
  }

  // The arrow's height: 0, 1, 2, 1, a gentle bounce that changes every third
  // frame so a page the player is reading is never a still picture.
  uint8_t bounce() const {
    const int step = static_cast<int>(anim_ * 30.0f) / 3;
    static const uint8_t kBob[4] = {0, 1, 2, 1};
    return kBob[step & 3];
  }

  static void drawDownArrow(gfx::Canvas& c, int16_t x, int16_t y, uint16_t colour) {
    for (int16_t row = 0; row < 3; ++row) {
      const int16_t w = static_cast<int16_t>(5 - row * 2);
      c.rect(static_cast<int16_t>(x + row), static_cast<int16_t>(y + row), w, 1, colour);
    }
  }

  bool itemInBag(const char* item, uint8_t length) const {
    for (uint8_t i = 0; i < bagCount_; ++i) {
      if (bag_[i].length == length && std::memcmp(bag_[i].text, item, length) == 0) return true;
    }
    return false;
  }

  bool canEverGet(const char* item, uint8_t length) const {
    for (uint8_t i = 0; i < story_.sceneCount; ++i) {
      const StoryScene& s = story_.scenes[i];
      if (s.takeLength == length && std::memcmp(s.take, item, length) == 0) return true;
    }
    return false;
  }

  void takeItem(const StoryScene& s) {
    if (s.takeLength == 0 || itemInBag(s.take, s.takeLength)) return;
    if (bagCount_ >= kStoryMaxItems) return;
    bag_[bagCount_].text = s.take;
    bag_[bagCount_].length = s.takeLength;
    ++bagCount_;
  }

  // Which of the scene's choices the bag opens, plus "Put it down" last.
  void rebuildVisible() {
    visible_ = 0;
    const StoryScene& s = story_.scenes[scene_];
    for (uint8_t j = 0; j < s.choiceCount; ++j) {
      const StoryChoice& ch = s.choices[j];
      if (ch.itemLength != 0 && !itemInBag(ch.item, ch.itemLength)) continue;
      visibleChoice_[visible_++] = j;
    }
    visibleChoice_[visible_] = 0xFF;
    ++visible_;
    if (cursor_ >= visible_) cursor_ = static_cast<uint8_t>(visible_ - 1);
  }

  void openScene(uint8_t index, bool opening) {
    if (index >= story_.sceneCount) return;
    scene_ = index;
    page_ = 0;
    cursor_ = 0;
    const StoryScene& s = story_.scenes[scene_];
    const uint64_t bit = 1ULL << (index & 63);
    uint64_t& word = visited_[index >> 6];
    const bool firstTime = (word & bit) == 0;
    word |= bit;
    if (!opening && firstTime) score_ += 10;
    if (!opening && firstTime && story_.isEnding(index)) score_ += 100;
    takeItem(s);
    lineCount_ = wrapScene(s, lines_);
    if (lineCount_ == 0) lineCount_ = 1;   // a scene with no text is still a page
    pageCount_ = static_cast<uint8_t>((lineCount_ + kStoryLinesPerPage - 1) / kStoryLinesPerPage);
    endingShown_ = story_.isEnding(index);
    rebuildVisible();
  }

  // For every scene, the choice that walks the shortest way to an ending (the
  // demo autopilot follows it). A scene with no way there stays -1.
  void computePlan() {
    for (int i = 0; i < kStoryMaxScenes; ++i) plan_[i] = -1;
    uint8_t dist[kStoryMaxScenes];
    for (uint8_t i = 0; i < story_.sceneCount; ++i) {
      dist[i] = story_.isEnding(i) ? 0 : 0xFF;
    }
    bool changed = true;
    for (int pass = 0; pass < story_.sceneCount && changed; ++pass) {
      changed = false;
      for (uint8_t s = 0; s < story_.sceneCount; ++s) {
        if (dist[s] == 0) continue;
        const StoryScene& sc = story_.scenes[s];
        for (uint8_t j = 0; j < sc.choiceCount; ++j) {
          const StoryChoice& ch = sc.choices[j];
          if (ch.itemLength != 0 && !canEverGet(ch.item, ch.itemLength)) continue;
          const int16_t t = story_.findScene(ch.target, ch.targetLength);
          if (t < 0 || dist[t] == 0xFF) continue;
          if (dist[s] > dist[t] + 1) {
            dist[s] = static_cast<uint8_t>(dist[t] + 1);
            changed = true;
          }
        }
      }
    }
    for (uint8_t s = 0; s < story_.sceneCount; ++s) {
      if (dist[s] == 0 || dist[s] == 0xFF) continue;
      const StoryScene& sc = story_.scenes[s];
      for (uint8_t j = 0; j < sc.choiceCount; ++j) {
        const StoryChoice& ch = sc.choices[j];
        if (ch.itemLength != 0 && !canEverGet(ch.item, ch.itemLength)) continue;
        const int16_t t = story_.findScene(ch.target, ch.targetLength);
        if (t >= 0 && dist[t] != 0xFF && dist[t] + 1 == dist[s]) {
          plan_[s] = static_cast<int8_t>(j);
          break;
        }
      }
    }
  }

  void restart() {
    finished_ = false;
    buttonDown_ = false;
    actionLeft_ = 0;
    actionButton_ = false;
    actionY_ = 0;
    score_ = 0;
    visited_[0] = 0;
    visited_[1] = 0;
    bagCount_ = 0;
    endingShown_ = false;
    anim_ = 0.0f;
    lastDir_ = 0;
    autoWait_ = 0;
    visible_ = 0;
    cursor_ = 0;
    page_ = 0;
    computePlan();
    if (story_.sceneCount > 0) openScene(0, true);
  }

  Story story_;
  bool packBroken_ = false;
  uint8_t scene_ = 0;
  uint8_t page_ = 0;
  uint8_t cursor_ = 0;
  uint8_t visible_ = 0;
  uint8_t visibleChoice_[kStoryMaxChoices + 1] = {};
  char lines_[kStoryMaxPages * kStoryLinesPerPage][kStoryLineChars + 1] = {};
  uint8_t lineCount_ = 0;
  uint8_t pageCount_ = 1;
  uint64_t visited_[2] = {};
  struct ItemRef {
    const char* text;
    uint8_t length;
  };
  ItemRef bag_[kStoryMaxItems] = {};
  uint8_t bagCount_ = 0;
  int8_t plan_[kStoryMaxScenes] = {};
  uint32_t score_ = 0;
  float anim_ = 0.0f;
  int8_t lastDir_ = 0;
  bool finished_ = false;
  bool endingShown_ = false;
  bool buttonDown_ = false;
  mutable uint8_t autoWait_ = 0;
  mutable uint8_t actionLeft_ = 0;
  mutable bool actionButton_ = false;
  mutable int8_t actionY_ = 0;
};

namespace {
LittleBook g_littleBook;
}

Minigame* littleBookGame() { return &g_littleBook; }

}  // namespace tama
