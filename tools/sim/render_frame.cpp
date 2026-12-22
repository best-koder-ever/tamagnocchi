// Desktop framebuffer simulator.
//
// Runs the *real* app: the same app::App, core::Pet and gfx::Canvas the board
// runs, with nothing faked. It drives the app with synthetic joystick frames to
// reach a screen, then writes both panels as a PPM. No board, no emulator.
// This is T0 of the dev loop in docs/DEV-LOOP.md.
//
//   ./sim out.ppm            # the home screen
//   ./sim out.ppm shop       # any of: home menu shop stats game result
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "app/app.h"
#include "app/builtin_comic.h"
#include "core/minigame.h"
#include "core/graveyard.h"
#include "core/song.h"
#include "gfx/canvas.h"
#include "gfx/demo_hero.h"
#include "gfx/demo_tiles.h"
#include "gfx/palette.h"
#include "gfx/sprite.h"
#include "gfx/tilemap.h"

using tama::app::App;
using tama::app::Screen;
using tama::gfx::Canvas;
namespace g = tama::gfx;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// One frame at rest, so state settles without any input.
void settle(App& app, int frames = 3) {
  tama::Input in;
  for (int i = 0; i < frames; ++i) app.tick(kDt, in);
}

// A copy of the joystick press the shell produces: level held for one frame
// with the edge flag set, then released.
void press(App& app) {
  tama::Input in;
  in.button = true;
  in.pressed = true;
  app.tick(kDt, in);
  in.pressed = false;
  app.tick(kDt, in);
}

// Positive steps move down the list: +100 on y is the stick pushed up, which
// the app turns into "previous item".
void move(App& app, int steps) {
  const int8_t dir = steps > 0 ? -100 : 100;
  for (int i = 0; i < (steps > 0 ? steps : -steps); ++i) {
    tama::Input in;
    in.y = dir;
    app.tick(kDt, in);       // the push steps once
    in.y = 0;
    app.tick(kDt, in);       // release, so the next push steps again
  }
}

// Drives the real app to a named screen. Returns false if the name is unknown.
bool driveTo(App& app, const char* screen) {
  app.begin(12345);
  // A little life first, so nothing renders from the default pose.
  app.tick(60.0f * 30.0f, tama::Input{});

  if (std::strcmp(screen, "home") == 0) return true;

  if (std::strcmp(screen, "menu") == 0) {
    press(app);
    return true;
  }
  if (std::strcmp(screen, "shop") == 0) {
    press(app);          // home -> menu
    move(app, 4);        // Feed, Play, Clean, Nuzzle -> Shop
    press(app);
    return true;
  }
  if (std::strcmp(screen, "games") == 0) {
    press(app);
    move(app, 1);
    press(app);
    return true;
  }
  if (std::strcmp(screen, "stats") == 0) {
    press(app);
    move(app, 5);        // -> Stats
    press(app);
    return true;
  }
  if (std::strcmp(screen, "game") == 0) {
    press(app);          // home -> menu, cursor on Feed
    move(app, 1);        // -> Play
    press(app);          // opens the game list
    press(app);          // start the highlighted game
    tama::Input in;
    in.x = 100;
    in.y = 40;
    for (int i = 0; i < 240; ++i) app.tick(kDt, in);
    return true;
  }
  if (std::strncmp(screen, "minigame-", 9) == 0) {
    char* end = nullptr;
    const long index = std::strtol(screen + 9, &end, 10);
    if (end == screen + 9 || *end != '\0' || index < 0 ||
        index >= tama::minigameCount()) return false;
    app.playGame(static_cast<uint8_t>(index));
    // Let the real instruction card finish, then render a short autopilot run
    // so the golden contains live gameplay rather than an empty first frame.
    for (int i = 0; i < 180 && app.screen() == Screen::Game; ++i) {
      tama::Input in;
      if (app.gameInputForTest(in)) app.tick(kDt, in);
      else app.tick(kDt, tama::Input{});
    }
    return app.screen() == Screen::Game;
  }
  if (std::strcmp(screen, "littlebook") == 0) {
    // Past the instruction card and still on the first page: the reading screen,
    // four lines of text and the bobbing "more" arrow.
    const uint8_t g = tama::minigameIndexOf("Little Book");
    if (g == 0xFF) return false;
    app.playGame(g);
    for (int i = 0; i < 165; ++i) app.tick(1.0f / 60.0f, tama::Input{});
    return app.screen() == Screen::Game;
  }
  if (std::strcmp(screen, "funeral") == 0) {
    // Die on the real clock path, then let a frame run so the app notices.
    app.forceGoneForTest();
    app.tick(kDt, tama::Input{});
    return true;
  }
  // The full yard: the case where the list scrolls and the field has two rows.
  if (std::strcmp(screen, "graveyard12") == 0) {
    tama::Graveyard yard;
    for (uint8_t i = 0; i < tama::kMaxGraves; ++i) {
      tama::Grave g;
      std::snprintf(g.name, sizeof g.name, "Rat%02u", static_cast<unsigned>(i));
      g.minutes = static_cast<uint16_t>(5 + i * 211);
      g.stage = 4;
      g.day = static_cast<uint16_t>(i);
      g.care = 90;
      yard.add(g);
    }
    app.setGraveyard(yard);
    press(app);          // home -> menu
    move(app, 9);        // -> Graves
    press(app);
    return true;
  }
  if (std::strcmp(screen, "graveyard") == 0) {
    // Three graves, so the list has something in it to line up and scroll.
    tama::Graveyard yard;
    // Oldest first, because the yard inserts at the front: adding them in this
    // order leaves Nutmeg, the newest and youngest, on the top row.
    const char* names[3] = {"Socks", "Pebble", "Nutmeg"};
    const uint16_t ages[3] = {2880, 185, 42};
    for (uint8_t i = 0; i < 3; ++i) {
      tama::Grave g;
      std::snprintf(g.name, sizeof g.name, "%s", names[i]);
      g.minutes = ages[i];
      g.stage = 3;
      g.day = 2;
      g.care = 80;
      yard.add(g);
    }
    app.setGraveyard(yard);
    press(app);          // home -> menu
    move(app, 9);        // -> Graves
    press(app);
    return true;
  }
  // The fight, in each of its three states.
  if (std::strcmp(screen, "fight") == 0) {
    press(app);          // home -> menu
    move(app, 10);       // -> Fight!
    press(app);          // the title card
    for (int i = 0; i < 3; ++i) app.tick(kDt, tama::Input{});
    return true;
  }
  if (std::strcmp(screen, "fightround") == 0) {
    press(app);
    move(app, 10);
    press(app);          // title
    tama::Input start;
    start.pressed = true;
    app.tick(kDt, start);
    // play it for a few seconds with the competent-player input, so the frame has
    // fighters mid-punch and effects on screen
    for (int i = 0; i < 200; ++i) {
      tama::Input in;
      if (app.fight().demoInput(in)) {
        app.tick(kDt, in);
      } else {
        app.tick(kDt, tama::Input{});
      }
    }
    return true;
  }
  if (std::strcmp(screen, "fightwon") == 0) {
    press(app);
    move(app, 10);
    press(app);
    tama::Input start;
    start.pressed = true;
    app.tick(kDt, start);
    // Hold the button down and let the punches land until somebody wins.
    for (int i = 0; i < 4000 && app.fight().phase() == tama::app::FightPhase::Fight; ++i) {
      tama::Input in;
      if (app.fight().demoInput(in)) {
        app.tick(kDt, in);
      } else {
        in.button = true;
        app.tick(kDt, in);
      }
    }
    for (int i = 0; i < 20; ++i) app.tick(kDt, tama::Input{});
    return true;
  }
  if (std::strcmp(screen, "fightbonus") == 0) {
    press(app);
    move(app, 10);
    press(app);
    tama::Input start;
    start.pressed = true;
    app.tick(kDt, start);
    // Win the fight the same way the fightwon scene does.
    for (int i = 0; i < 4000 && app.fight().phase() == tama::app::FightPhase::Fight; ++i) {
      tama::Input in;
      if (app.fight().demoInput(in)) {
        app.tick(kDt, in);
      } else {
        in.button = true;
        app.tick(kDt, in);
      }
    }
    for (int i = 0; i < 20; ++i) app.tick(kDt, tama::Input{});
    // The press takes the winners to the machine; then hit it a few times so the
    // frame has her arm out and the shelves already thinned.
    app.tick(kDt, start);
    // Tap on the green, the way a player does: the stage only counts a press
    // while the marker is in the middle.
    for (int i = 0; i < 210; ++i) {
      tama::Input in;
      const float m = app.fight().bonusMarker();
      in.pressed = fabsf(m - 0.5f) < 0.05f;
      app.tick(kDt, in);
    }
    return true;
  }
  if (std::strcmp(screen, "fightfinish") == 0) {
    // The finish scene of the candy machine: win the fight, tap the green nine
    // times for the top tier, then let the whistle go and stop two seconds into
    // the celebration, with the row of sweets landed and the caption up.
    press(app);
    move(app, 10);
    press(app);
    tama::Input start;
    start.pressed = true;
    app.tick(kDt, start);
    for (int i = 0; i < 4000 && app.fight().phase() == tama::app::FightPhase::Fight; ++i) {
      tama::Input in;
      if (app.fight().demoInput(in)) {
        app.tick(kDt, in);
      } else {
        in.button = true;
        app.tick(kDt, in);
      }
    }
    for (int i = 0; i < 20; ++i) app.tick(kDt, tama::Input{});
    app.tick(kDt, start);   // the win -> the machine
    // kDt is a sixtieth of a second here, so the twelve seconds are 720 frames.
    for (int i = 0; i < 60 * 12 && app.fight().candyWon() == 0; ++i) {
      tama::Input in;
      const float m = app.fight().bonusMarker();
      in.pressed = fabsf(m - 0.5f) < 0.05f;
      in.button = in.pressed;
      app.tick(kDt, in);
    }
    for (int i = 0; i < 60 * 2; ++i) app.tick(kDt, tama::Input{});
    return true;
  }
  if (std::strcmp(screen, "music") == 0) {
    // The card is not available to the simulator, so give the player a track list
    // and answer its load request the way main.cpp does - the screen is then the
    // real one, mid-playback.
    static const char* kNames[] = {"meadow.sng", "sleepy.sng"};
    app.setSongList(kNames, 2);
    press(app);          // -> menu
    move(app, 7);        // -> Music
    press(app);          // open the player
    if (app.takeSongRequest() != 0xFF) {
      static const char kSong[] =
          "title Meadow\nbpm 132\nv0 triangle 150\nv1 pulse 110\nv2 noise 45\n"
          "0 0 G5 2\n0 2 E5 2\n0 4 C5 2\n0 6 E5 2\n0 8 G5 2\n0 10 A5 2\n0 12 G5 4\n"
          "1 0 C3 8\n1 8 G2 8\n2 0 C5 1\n";
      static tama::Song song;
      const char* err = "";
      if (tama::parseSong(kSong, song, &err)) app.provideSong(song);
    }
    tama::Input in;
    for (int i = 0; i < 90; ++i) app.tick(kDt, in);   // a second and a half in
    return true;
  }
  if (std::strcmp(screen, "comics") == 0) {
    // The chooser with three comics, so the list, the highlight and the window
    // are all exercised: this screen only appears when the card holds more than
    // one.
    static const char* kComicNames[] = {"first-day.tbc", "moon-rat.tbc", "the-big-nap.tbc"};
    app.setComicList(kComicNames, 3);
    app.setComic(tama::kBuiltinComic, tama::kBuiltinComicBytes);
    press(app);
    move(app, 8);
    press(app);
    move(app, 1);
    return true;
  }
  if (std::strcmp(screen, "comic") == 0) {
    // The reader, on the built-in sample: no card needed, because the sample
    // ships in flash and is the same .tbc the installer writes.
    app.setComic(tama::kBuiltinComic, tama::kBuiltinComicBytes);
    press(app);          // -> menu
    move(app, 8);        // -> Comics
    press(app);          // open the reader
    tama::Input in;
    for (int i = 0; i < 6; ++i) app.tick(kDt, in);
    return true;
  }
  if (std::strcmp(screen, "simon") == 0) {
    press(app);          // -> menu
    move(app, 1);        // -> Play
    press(app);          // game list
    move(app, 4);        // Cheese Rush, Nuzzle, Tail Chase, Beat Drop -> Simon
    press(app);          // start it
    tama::Input in;
    for (int i = 0; i < 30; ++i) app.tick(kDt, in);   // let the phrase start
    return true;
  }
  if (std::strcmp(screen, "intro") == 0) {
    // The instruction card is up for kGameIntro (2.5 s) and no other scene stops
    // inside it - minigame-N ticks 180 frames and is well past it. This freezes
    // the three-line card (name / goal / control) so its layout and wording are a
    // golden, not only a string-width assertion. Whisker Reflex, because its
    // control line was the one that named its timer instead of the stick.
    app.playGame(5);
    for (int i = 0; i < 40; ++i) app.tick(kDt, tama::Input{});
    return app.screen() == Screen::Game;
  }
  if (std::strcmp(screen, "simonerror") == 0) {
    app.playGame(4);
    // Let the instruction and the first phrase play. Ask the game's own demo
    // helper for the expected arrow, then deliberately push its opposite so the
    // review frame shows the same wrong-answer cue that a player sees.
    for (int i = 0; i < 360 && app.screen() == Screen::Game; ++i) {
      tama::Input expected;
      app.gameInputForTest(expected);
      if (expected.x != 0 || expected.y != 0) {
        tama::Input wrong;
        wrong.x = static_cast<int8_t>(-expected.x);
        wrong.y = static_cast<int8_t>(-expected.y);
        app.tick(kDt, wrong);
        settle(app, 3);
        return app.screen() == Screen::Game;
      }
      app.tick(kDt, tama::Input{});
    }
    return false;
  }
  if (std::strcmp(screen, "mazewall") == 0) {
    app.playGame(6);
    for (int i = 0; i < 160; ++i) app.tick(kDt, tama::Input{});  // past the instruction card
    tama::Input bump;
    bump.y = 100;  // the start cell's outer north wall
    app.tick(kDt, bump);
    settle(app, 1);
    return app.screen() == Screen::Game;
  }
  if (std::strcmp(screen, "result") == 0) {
    press(app);
    move(app, 1);
    press(app);          // game list
    press(app);          // start
    // Play the run out with the game's own autopilot, stopping the moment the
    // result screen appears: left deflection is "back", so carrying on would
    // walk off the screen we came for. The rolling diagonal this used to use
    // hovered on the cat's row, which the chasing cat now catches - it came out
    // as a zero-coin result screen.
    for (int i = 0; i < 33 * 60 && app.screen() == Screen::Game; ++i) {
      tama::Input in;
      if (!app.gameInputForTest(in)) break;
      app.tick(kDt, in);
    }
    settle(app, 3);
    return app.screen() == Screen::Result;
  }
  return false;
}

void writePpm(const char* path, const uint16_t* left, const uint16_t* right, int w, int h) {
  std::FILE* f = std::fopen(path, "wb");
  if (f == nullptr) {
    std::printf("cannot write %s\n", path);
    return;
  }
  const int fullW = w * 2;
  std::fprintf(f, "P6\n%d %d\n255\n", fullW, h);
  std::vector<uint8_t> row(static_cast<size_t>(fullW) * 3);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < fullW; ++x) {
      const uint16_t v = x < w ? left[y * w + x] : right[y * w + (x - w)];
      row[x * 3 + 0] = static_cast<uint8_t>(((v >> 11) & 0x1F) * 255 / 31);
      row[x * 3 + 1] = static_cast<uint8_t>(((v >> 5) & 0x3F) * 255 / 63);
      row[x * 3 + 2] = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
    }
    std::fwrite(row.data(), 1, row.size(), f);
  }
  std::fclose(f);
}

// The colour layer's own scene, not an app screen: a swatch sheet for the
// 16-colour tile/sprite code (gfx/palette.h, gfx/tilemap.h, tools/spritec.py).
// Panel A is a tilemap from the generated demo sheet with sprites on top -
// normal, flipped both ways, recoloured - and a dithered shadow band. Panel B
// is the swatch: every tile, the hero in its four drawings, and a dither ramp
// from level 0 to 16, so the ordered pattern is pinned too.
void drawTileScene(Canvas& c) {
  static uint8_t map[16 * 20];
  for (int y = 0; y < 20; ++y) {
    for (int x = 0; x < 16; ++x) {
      uint8_t t = 0;                       // brick floor
      if (y >= 12) {
        t = 3;                             // steel floor
      } else if (y == 10 || y == 11) {
        t = 2;                             // a water channel
      } else if ((x + y) % 5 == 0) {
        t = 1;                             // grass tufts
      }
      if (y < 10 && (x == 4 || x == 11) && (y & 2) != 0) t |= g::kTileFlipX;
      map[y * 16 + x] = t;
    }
  }
  g::drawTilemap(c, map, 16, 20, g::kDemoTiles, g::kDemoTilesCount, 0, 0);

  const g::Sprite& hero = g::kDemoHero[0];
  uint16_t lut[16];
  g::spriteLut(hero, lut);
  g::blit(c, hero, 16, 44);
  g::blitLut(c, hero, 48, 44, lut, true, false);
  g::blitLut(c, hero, 80, 44, lut, false, true);
  g::solidLut(lut, g::kPico8[8]);
  g::blitLut(c, hero, 96, 44, lut);

  g::ditherRect(c, 0, 96, 128, 32, g::kPico8[0], g::kPico8[1], 8);
  g::drawText(c, "TILES 16", 8, 140, 0xFFFF, static_cast<uint8_t>(1));
}

void drawTileSwatch(Canvas& c) {
  c.fill(g::kPico8[0]);
  for (uint8_t i = 0; i < g::kDemoTilesCount; ++i) {
    g::blit(c, g::kDemoTiles[i], static_cast<int16_t>(8 + i * 10), 8);
  }
  const g::Sprite& hero = g::kDemoHero[0];
  uint16_t lut[16];
  g::spriteLut(hero, lut);
  g::blit(c, hero, 8, 24);
  g::blitLut(c, hero, 32, 24, lut, true, false);
  g::blitLut(c, hero, 56, 24, lut, false, true);
  g::solidLut(lut, g::kPico8[8]);
  g::blitLut(c, hero, 80, 24, lut);
  for (int level = 0; level <= 16; ++level) {
    g::ditherRect(c, 8, static_cast<int16_t>(48 + level * 6), 112, 6, g::kPico8[12],
                  g::kPico8[0], static_cast<uint8_t>(level));
  }
}

const char* screenName(Screen s) {
  switch (s) {
    case Screen::Home: return "home";
    case Screen::Menu: return "menu";
    case Screen::Games: return "games";
    case Screen::Shop: return "shop";
    case Screen::Game: return "game";
    case Screen::Result: return "result";
    case Screen::Stats: return "stats";
    case Screen::Music: return "music";
    case Screen::Comics: return "comics";
    case Screen::Comic: return "comic";
    case Screen::Funeral: return "funeral";
    case Screen::Graveyard: return "graveyard";
    case Screen::Fight: return "fight";
  }
  return "?";
}

}  // namespace

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "frame.ppm";
  const char* wanted = argc > 2 ? argv[2] : "home";

  std::vector<uint16_t> aBuf(static_cast<size_t>(g::kPanelWidth) * g::kPanelHeight);
  std::vector<uint16_t> bBuf(static_cast<size_t>(g::kPanelWidth) * g::kPanelHeight);
  Canvas panelA(aBuf.data(), g::kPanelWidth, g::kPanelHeight);
  Canvas panelB(bBuf.data(), g::kPanelWidth, g::kPanelHeight);

  if (std::strcmp(wanted, "tiles") == 0) {
    drawTileScene(panelA);
    drawTileSwatch(panelB);
    writePpm(out, aBuf.data(), bBuf.data(), g::kPanelWidth, g::kPanelHeight);
    const g::TextGuard& tg = g::textGuard();
    std::printf("wrote %s  (%dx%d, both panels) screen=tiles\n", out, g::kPanelWidth * 2,
                g::kPanelHeight);
    std::printf("text drawn=%u clipped=%u widest=%u \"%s\"\n", static_cast<unsigned>(tg.drawn),
                static_cast<unsigned>(tg.clipped), static_cast<unsigned>(tg.widest),
                tg.widestText);
    return tg.clipped == 0 ? 0 : 1;
  }

  App app;
  if (!driveTo(app, wanted)) {
    std::printf("unknown screen '%s' (home menu shop stats game result music funeral graveyard)\n", wanted);
    return 2;
  }

  app.drawTop(panelA);
  app.drawMain(panelB);
  writePpm(out, aBuf.data(), bBuf.data(), g::kPanelWidth, g::kPanelHeight);

  std::printf("wrote %s  (%dx%d, both panels) screen=%s\n", out, g::kPanelWidth * 2,
              g::kPanelHeight, screenName(app.screen()));
  // Text that does not fit is silent data loss, so say it out loud: the widest
  // string drawn and how many were clipped by an edge.
  const g::TextGuard& tg = g::textGuard();
  std::printf("text drawn=%u clipped=%u widest=%u \"%s\"\n", static_cast<unsigned>(tg.drawn),
              static_cast<unsigned>(tg.clipped), static_cast<unsigned>(tg.widest), tg.widestText);
  std::printf("pet: %s, %s, %d hearts, mood %s, coins %u\n", tama::stageName(app.pet().stage()),
              tama::stateName(app.pet().state()), static_cast<int>(app.pet().hearts()),
              tama::moodName(app.pet().mood()), static_cast<unsigned>(app.wallet().coins));
  // The scene name and the screen name are not always the same string ("simon"
  // drives to Screen::Game), so success is "driveTo worked", which was checked
  // before rendering. Returning 1 here made a valid scene look like a failure.
  (void)wanted;
  return 0;
}
