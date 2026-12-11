// Desktop framebuffer simulator.
//
// Runs the real gfx::Canvas code and the real core::Pet rules, draws both
// panels, and writes a PPM. No board, no emulator, no flash. This is T0 of the
// dev loop in docs/DEV-LOOP.md.
//
//   g++ -std=c++17 -Iinclude src/core/pet.cpp tools/sim/render_frame.cpp -o sim
//   ./sim out.ppm
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vector>

#include "core/minigame.h"
#include "core/pet.h"
#include "gfx/canvas.h"
#include "gfx/sprite.h"

using tama::gfx::Canvas;
using tama::Minigame;
using tama::gfx::rgb565;
namespace g = tama::gfx;
using tama::gfx::drawText;
using tama::gfx::drawTextCentred;

namespace {

// --- the rat ----------------------------------------------------------------
// Deliberately assembled from primitives so it scales and recolours for free.
void drawRat(Canvas& c, tama::Mood mood, int16_t cx, int16_t groundY,
             Minigame::Reaction reaction = Minigame::Reaction::Neutral) {
  const bool sad = mood == tama::Mood::Fainted || mood == tama::Mood::Sick ||
                   reaction == Minigame::Reaction::Worried;
  const bool happy = mood == tama::Mood::Happy ||
                     reaction == Minigame::Reaction::Cheering;
  const uint16_t fur = rgb565(178, 150, 132);
  const uint16_t furDark = rgb565(138, 112, 98);
  const uint16_t belly = rgb565(222, 208, 196);
  const uint16_t pink = rgb565(232, 158, 168);
  const uint16_t ink = rgb565(38, 30, 30);

  const int16_t bodyY = static_cast<int16_t>(groundY - (sad ? 12 : 16));

  // tail: a chain of shrinking circles, curving up and to the right
  for (int i = 0; i < 7; ++i) {
    const float t = i / 6.0f;
    const int16_t tx = static_cast<int16_t>(cx + 20 + t * 16);
    const int16_t ty = static_cast<int16_t>(bodyY + 6 - t * t * 26);
    c.circle(tx, ty, static_cast<int16_t>(3 - t * 1.6f), furDark);
  }

  // body and head
  c.ellipse(cx, bodyY, 19, 14, fur);
  c.ellipse(cx, static_cast<int16_t>(bodyY + 4), 13, 8, belly);

  const int16_t headY = static_cast<int16_t>(bodyY - 12);
  c.circle(cx, headY, 12, fur);

  // ears
  c.circle(static_cast<int16_t>(cx - 9), static_cast<int16_t>(headY - 9), 6, fur);
  c.circle(static_cast<int16_t>(cx + 9), static_cast<int16_t>(headY - 9), 6, fur);
  c.circle(static_cast<int16_t>(cx - 9), static_cast<int16_t>(headY - 9), 3, pink);
  c.circle(static_cast<int16_t>(cx + 9), static_cast<int16_t>(headY - 9), 3, pink);

  // eyes: open dots, or happy arcs, or sleepy lines
  if (sad) {
    c.hLine(static_cast<int16_t>(cx - 7), static_cast<int16_t>(headY - 2), 4, ink);
    c.hLine(static_cast<int16_t>(cx + 3), static_cast<int16_t>(headY - 2), 4, ink);
  } else if (happy) {
    c.hLine(static_cast<int16_t>(cx - 7), static_cast<int16_t>(headY - 1), 3, ink);
    c.hLine(static_cast<int16_t>(cx + 4), static_cast<int16_t>(headY - 1), 3, ink);
  } else {
    c.circle(static_cast<int16_t>(cx - 5), headY, 2, ink);
    c.circle(static_cast<int16_t>(cx + 5), headY, 2, ink);
  }

  // nose and whiskers
  c.circle(cx, static_cast<int16_t>(headY + 5), 2, pink);
  for (int i = -1; i <= 1; ++i) {
    const int16_t wy = static_cast<int16_t>(headY + 4 + i * 2);
    c.hLine(static_cast<int16_t>(cx - 14), wy, 6, furDark);
    c.hLine(static_cast<int16_t>(cx + 9), wy, 6, furDark);
  }

  // feet
  c.ellipse(static_cast<int16_t>(cx - 9), static_cast<int16_t>(groundY - 2), 5, 3, furDark);
  c.ellipse(static_cast<int16_t>(cx + 9), static_cast<int16_t>(groundY - 2), 5, 3, furDark);
}

void drawScene(Canvas& c, const tama::Pet& pet,
               Minigame::Reaction reaction = Minigame::Reaction::Neutral) {
  // sky
  c.gradient(0, 0, g::kPanelWidth, 96, rgb565(120, 170, 220), rgb565(206, 228, 242));
  // a couple of cheese-holed hills
  c.ellipse(30, 104, 44, 26, rgb565(150, 176, 120));
  c.ellipse(100, 108, 40, 24, rgb565(132, 160, 106));
  c.circle(22, 96, 4, rgb565(118, 142, 92));
  c.circle(44, 104, 3, rgb565(118, 142, 92));
  c.circle(96, 100, 4, rgb565(104, 128, 82));
  // ground
  c.rect(0, 112, g::kPanelWidth, 48, rgb565(108, 138, 84));
  c.gradient(0, 112, g::kPanelWidth, 18, rgb565(122, 152, 94), rgb565(108, 138, 84));

  drawRat(c, pet.mood(), 58, 140, reaction);

  // When the rat is reacting to a game, say so - it is the point of two screens.
  if (reaction != Minigame::Reaction::Neutral) {
    drawTextCentred(c, reaction == Minigame::Reaction::Cheering ? "GO!" : "CAREFUL!",
                    64, 28, rgb565(250, 240, 200), 2);
  }

  drawTextCentred(c, tama::moodName(pet.mood()), 64, 6, rgb565(60, 70, 90));
  drawTextCentred(c, "MY RAT", 64, 14, rgb565(40, 50, 70), 2);

  // a floating heart when the rat is happy or cheering
  if (pet.mood() == tama::Mood::Happy || reaction == Minigame::Reaction::Cheering) {
    c.circle(92, 44, 4, rgb565(230, 96, 120));
    c.circle(100, 44, 4, rgb565(230, 96, 120));
    c.triangle(86, 46, 106, 46, 96, 58, rgb565(230, 96, 120));
  }
}

// --- panel B: the interface -------------------------------------------------
void drawHud(Canvas& c, const tama::Pet& pet, uint32_t coins) {
  c.fill(rgb565(28, 30, 38));

  // hearts, straight from the pet
  const int hearts = pet.hearts();
  for (int i = 0; i < 5; ++i) {
    const int16_t hx = static_cast<int16_t>(8 + i * 23);
    const uint16_t col = i < hearts ? rgb565(226, 74, 96) : rgb565(64, 66, 76);
    c.circle(static_cast<int16_t>(hx), 18, 5, col);
    c.circle(static_cast<int16_t>(hx + 9), 18, 5, col);
    c.triangle(static_cast<int16_t>(hx - 4), 21, static_cast<int16_t>(hx + 13), 21,
               static_cast<int16_t>(hx + 4), 33, col);
  }

  // stat bars, labelled
  const float vals[4] = {1.0f - pet.hunger() / 100.0f, pet.happiness() / 100.0f,
                         pet.energy() / 100.0f, pet.hygiene() / 100.0f};
  const char* names[4] = {"FOOD", "HAPPY", "ENERGY", "CLEAN"};
  const uint16_t cols[4] = {rgb565(240, 170, 60), rgb565(120, 200, 120),
                            rgb565(110, 170, 230), rgb565(180, 150, 220)};
  for (int i = 0; i < 4; ++i) {
    const int16_t y = static_cast<int16_t>(56 + i * 20);
    drawText(c, names[i], 8, static_cast<int16_t>(y - 1), rgb565(150, 156, 170));
    c.frameRect(10, static_cast<int16_t>(y + 7), 108, 8, rgb565(70, 74, 86));
    const int16_t w = static_cast<int16_t>((108 - 4) * vals[i]);
    c.rect(12, static_cast<int16_t>(y + 9), w, 4, cols[i]);
  }

  // coins
  for (int i = 0; i < 3; ++i) {
    c.ellipse(18, static_cast<int16_t>(144 + i * 3), 7, 3, rgb565(226, 190, 70));
  }
  char buf[16];
  std::snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(coins));
  drawText(c, buf, 30, 142, rgb565(240, 210, 100));

  // stage name, right aligned
  drawText(c, tama::stageName(pet.stage()), 64, 142, rgb565(190, 196, 210));

  // stage progress pips along the bottom
  const int stage = static_cast<int>(pet.stage());
  for (int i = 0; i < 5; ++i) {
    const uint16_t col = i <= stage ? rgb565(230, 200, 90) : rgb565(60, 64, 74);
    c.circle(static_cast<int16_t>(96 + i * 7), 150, 2, col);
  }
}

void writePpm(const char* path, const uint16_t* left, const uint16_t* right, int w, int h) {
  std::FILE* f = std::fopen(path, "wb");
  if (f == nullptr) return;
  const int fullW = w * 2;
  std::fprintf(f, "P6\n%d %d\n255\n", fullW, h);
  std::vector<uint8_t> row(static_cast<size_t>(fullW) * 3);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < fullW; ++x) {
      const uint16_t v = x < w ? left[y * w + x] : right[y * w + (x - w)];
      const uint8_t r = static_cast<uint8_t>(((v >> 11) & 0x1F) * 255 / 31);
      const uint8_t gg = static_cast<uint8_t>(((v >> 5) & 0x3F) * 255 / 63);
      const uint8_t b = static_cast<uint8_t>((v & 0x1F) * 255 / 31);
      row[x * 3 + 0] = r;
      row[x * 3 + 1] = gg;
      row[x * 3 + 2] = b;
    }
    std::fwrite(row.data(), 1, row.size(), f);
  }
  std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "frame.ppm";
  const bool gameScene = argc > 2 && std::strcmp(argv[2], "game") == 0;

  std::vector<uint16_t> aBuf(static_cast<size_t>(g::kPanelWidth) * g::kPanelHeight);
  std::vector<uint16_t> bBuf(static_cast<size_t>(g::kPanelWidth) * g::kPanelHeight);
  Canvas panelA(aBuf.data(), g::kPanelWidth, g::kPanelHeight);
  Canvas panelB(bBuf.data(), g::kPanelWidth, g::kPanelHeight);

  tama::Pet pet;
  // Give it a little life so the frame is not the default pose.
  pet.update(60.0f * 20.0f);
  pet.pet();
  if (gameScene) {
    // The signature two-screen moment: B is the game, A is the rat reacting.
    Minigame* rush = tama::makeMinigame(tama::minigameIndexOf("Cheese Rush"));
    if (rush != nullptr) {
      rush->reset(2024);
      tama::Input in;
      in.x = 40;
      in.y = 20;
      for (int i = 0; i < 300; ++i) rush->update(in, 1.0f / 60.0f);
      drawScene(panelA, pet, rush->reaction());
      rush->draw(panelB);
    } else {
      drawScene(panelA, pet);
      drawHud(panelB, pet, 37);
    }
  } else {
    drawScene(panelA, pet);
    drawHud(panelB, pet, /*coins=*/37);
  }
  writePpm(out, aBuf.data(), bBuf.data(), g::kPanelWidth, g::kPanelHeight);

  std::printf("wrote %s  (%dx%d, both panels)\n", out, g::kPanelWidth * 2, g::kPanelHeight);
  std::printf("pet: %s, %s, %d hearts, mood %s\n", tama::stageName(pet.stage()),
              tama::stateName(pet.state()), static_cast<int>(pet.hearts()),
              tama::moodName(pet.mood()));
  return 0;
}
