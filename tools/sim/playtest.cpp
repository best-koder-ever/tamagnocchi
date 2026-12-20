// A playable terminal simulator: the real app, the real minigames, keyboard in,
// ASCII out. No board, no emulator, no window system.
//
// Why this exists: the host tests play each game with a *competent* autopilot
// that reacts instantly and never misses, and every game passed. A person then
// tried them and said they did not really work. An autopilot proves a game is
// winnable in principle; it cannot tell you whether it *feels* like anything.
// This can be played at a desk, and it can also dump a frame to text so the
// layout and the motion can be looked at without a screen.
//
//   build/playtest                 # play: arrows/WASD, space, 1-8, r, q
//   build/playtest --dump cheese   # one frame of a game, as text
//   build/playtest --script cheese "r:60 u:8 r:8"   # drive it, then dump
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <ctime>
#include <string>
#include <vector>

#include <termios.h>
#include <unistd.h>

#include "app/app.h"
#include "core/minigame.h"
#include "gfx/canvas.h"
#include "gfx/sprite.h"

namespace {

constexpr float kDt = 1.0f / 30.0f;
using tama::app::App;
using tama::app::Screen;
using tama::gfx::Canvas;

const char* const kRamp = " .:-=+*#%@";

// 2x2 pixels per character cell: 64 columns by 80 rows, which fits an ordinary
// terminal and still shows the whole 128x160 panel.
constexpr int kCols = tama::gfx::kPanelWidth / 2;
constexpr int kRows = tama::gfx::kPanelHeight / 2;

char shade(const uint16_t* buf, int x0, int y0) {
  int sum = 0;
  for (int dy = 0; dy < 2; ++dy) {
    for (int dx = 0; dx < 2; ++dx) {
      const uint16_t v = buf[(y0 + dy) * tama::gfx::kPanelWidth + (x0 + dx)];
      const int r = (v >> 11) & 0x1F;
      const int g = (v >> 5) & 0x3F;
      const int b = v & 0x1F;
      sum += (r * 2 + g * 3 + b) / 6;
    }
  }
  const int level = (sum * 9) / (4 * 31);
  return kRamp[level < 0 ? 0 : (level > 9 ? 9 : level)];
}

// Panel B is the game and panel A is the pet's face, so B is what gets shown.
// Rendering A by default gave a perfect view of the rat and none of the game -
// which is a confusing thing to look at when the question is "why does the game
// not work".
void renderPanels(const uint16_t* a, const uint16_t* b, bool showBoth, std::string& out) {
  out.clear();
  for (int row = 0; row < kRows; ++row) {
    if (showBoth) {
      for (int col = 0; col < kCols; ++col) out += shade(a, col * 2, row * 2);
      out += " |";
    }
    for (int col = 0; col < kCols; ++col) out += shade(b, col * 2, row * 2);
    out += '\n';
  }
}

// The app's main panel is B; A is the pet's face. Playing needs B, so by default
// only B is drawn, with A beside it when there is room.
struct Harness {
  App app;
  std::vector<uint16_t> bufA, bufB;
  Canvas a, b;
  uint8_t game = 0;

  Harness()
      : bufA(static_cast<size_t>(tama::gfx::kPanelWidth) * tama::gfx::kPanelHeight),
        bufB(static_cast<size_t>(tama::gfx::kPanelWidth) * tama::gfx::kPanelHeight),
        a(bufA.data(), tama::gfx::kPanelWidth, tama::gfx::kPanelHeight),
        b(bufB.data(), tama::gfx::kPanelWidth, tama::gfx::kPanelHeight) {}

  void start(uint8_t index, uint32_t seed) {
    app.begin(seed);
    game = index;
    loadGame();
  }

  // Jump straight into a game: the menu walk is real, but there is no reason to
  // make a playtester do it every time.
  void loadGame() {
    app.begin(2024 + game);
    app.playGame(game);
  }

  void frame(const tama::Input& in) {
    app.tick(kDt, in);
    app.drawTop(a);
    app.drawMain(b);
  }
};

// --- input ------------------------------------------------------------------
struct Keys {
  bool left = false, right = false, up = false, down = false, button = false;
  bool quit = false;
  int pickGame = -1;
  bool restart = false;
};

tama::Input toInput(const Keys& k, bool& prevButton) {
  tama::Input in;
  in.x = static_cast<int8_t>((k.right ? 100 : 0) - (k.left ? 100 : 0));
  in.y = static_cast<int8_t>((k.up ? 100 : 0) - (k.down ? 100 : 0));
  in.button = k.button;
  in.pressed = k.button && !prevButton;
  prevButton = k.button;
  return in;
}

// Reads whatever is waiting on stdin without blocking.
int readKey() {
  unsigned char c = 0;
  const ssize_t n = ::read(STDIN_FILENO, &c, 1);
  if (n != 1) return -1;
  if (c != 0x1B) return c;   // not an escape sequence
  unsigned char seq[2];
  if (::read(STDIN_FILENO, &seq[0], 1) != 1) return -1;
  if (::read(STDIN_FILENO, &seq[1], 1) != 1) return -1;
  if (seq[0] == '[') {
    switch (seq[1]) {
      case 'A': return 'w';
      case 'B': return 's';
      case 'C': return 'd';
      case 'D': return 'a';
      default: return -1;
    }
  }
  return -1;
}

void applyKey(int c, Keys& k) {
  switch (c) {
    case 'a': case 'A': k.left = true; break;
    case 'd': case 'D': k.right = true; break;
    case 'w': case 'W': k.up = true; break;
    case 's': case 'S': k.down = true; break;
    case ' ': k.button = true; break;
    case 'q': case 'Q': k.quit = true; break;
    case 'r': case 'R': k.restart = true; break;
    case '1': case '2': case '3': case '4': case '5':
    case '6': case '7': case '8': case '9':
      k.pickGame = c - '1';
      break;
    default: break;
  }
}

// A key up is indistinguishable from "not pressed" with this simple reader, so a
// held key is re-pressed every frame unless it is released by repeating the
// opposite. Keep it honest: treat a key as held for a short window after it is
// seen, which is enough for these games.
struct Held {
  int frames[256] = {0};
  void tick() {
    for (int i = 0; i < 256; ++i) {
      if (frames[i] > 0) --frames[i];
    }
  }
  void see(int c) {
    if (c >= 0 && c < 256) frames[c] = 4;
  }
  bool on(int c) const { return frames[c] > 0; }
};

void dumpFrame(Harness& h, bool both) {
  std::string out;
  renderPanels(h.bufA.data(), h.bufB.data(), both, out);
  std::fputs(out.c_str(), stdout);
}

// A script is a list of "keys:frames", e.g. "r:30 d:10 r:20".
void runScript(Harness& h, const char* script) {
  const char* p = script;
  while (*p != '\0') {
    while (*p == ' ') ++p;
    if (*p == '\0') break;
    char what[16];
    int n = 0;
    int i = 0;
    while (*p != ':' && *p != '\0' && i < 15) what[i++] = *p++;
    what[i] = '\0';
    if (*p == ':') ++p;
    while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0');
    if (n <= 0) n = 1;

    Keys k;
    if (std::strcmp(what, "u") == 0) k.up = true;
    else if (std::strcmp(what, "d") == 0) k.down = true;
    else if (std::strcmp(what, "l") == 0) k.left = true;
    else if (std::strcmp(what, "r") == 0) k.right = true;
    else if (std::strcmp(what, "b") == 0) k.button = true;
    // "n" is nothing: idle frames, which is how a test waits something out.

    bool prev = false;
    for (int f = 0; f < n; ++f) h.frame(toInput(k, prev));
  }
}

// One short name per game. The count is taken from the array, not from
// minigameCount(), because reading past the end of this table is a segfault in
// a tool - and adding a sixth game did exactly that: "beat" matched before the
// loop could run off the end, "--dump 'Beat Drop'" did not.
const char* const kGameShort[] = {"cheese", "nuzzle", "tail", "beat", "simon",
                                  "whisker", "maze", "snake", "book", "millipe", "1944"};
constexpr uint8_t kShortCount = sizeof(kGameShort) / sizeof(kGameShort[0]);

// How many pixels differ between two frames, counting only the play field - the
// HUD has a clock ticking in it, which would make every frame look busy.
int fieldDiff(const std::vector<uint16_t>& x, const std::vector<uint16_t>& y) {
  int n = 0;
  for (int16_t row = tama::kFieldTop; row <= tama::kFieldBottom; ++row) {
    for (int16_t col = 0; col < tama::gfx::kPanelWidth; ++col) {
      const size_t i = static_cast<size_t>(row) * tama::gfx::kPanelWidth + col;
      if (x[i] != y[i]) ++n;
    }
  }
  return n;
}

// The HUD band: the top of the panel, where every game puts its score. A change
// up there is feedback the player can feel - a number that moved - as opposed to
// the field, which is the game itself.
int hudDiff(const std::vector<uint16_t>& x, const std::vector<uint16_t>& y) {
  int n = 0;
  for (int16_t row = 0; row < tama::kFieldTop; ++row) {
    for (int16_t col = 0; col < tama::gfx::kPanelWidth; ++col) {
      const size_t i = static_cast<size_t>(row) * tama::gfx::kPanelWidth + col;
      if (x[i] != y[i]) ++n;
    }
  }
  return n;
}

// Any difference across a whole panel, for the pet's screen.
int panelDiff(const std::vector<uint16_t>& x, const std::vector<uint16_t>& y) {
  int n = 0;
  for (size_t i = 0; i < x.size() && i < y.size(); ++i) {
    if (x[i] != y[i]) ++n;
  }
  return n;
}

// A hash of the play field, for comparing two runs frame by frame without
// holding 6 MB of pixels. A difference means the frames differ; a collision is
// a 1-in-4-billion reason to look again by hand.
uint32_t fieldHash(const std::vector<uint16_t>& px) {
  uint32_t h = 2166136261u;
  for (int16_t row = tama::kFieldTop; row <= tama::kFieldBottom; ++row) {
    for (int16_t col = 0; col < tama::gfx::kPanelWidth; ++col) {
      h = (h ^ px[static_cast<size_t>(row) * tama::gfx::kPanelWidth + col]) * 16777619u;
    }
  }
  return h;
}

// Plays a game with `lag` frames of reaction delay: the autopilot still knows
// what it is doing, but the input arrives as late as a person's would. The
// perfect autopilot in the host tests proves a game is winnable in principle;
// this asks whether it is winnable by someone with a nervous system.
// How a person actually plays each game, in frames of commitment. A stick game
// is steered continuously (a direction stands for ~100 ms); a wiggle game has to
// alternate faster than that; a rhythm game is a single well-timed press.
int humanHoldFrames(uint8_t game) {
  switch (game) {
    case 0: return 3;   // Cheese Rush: steering
    case 1: return 4;   // Nuzzle: wiggling, but a hand reverses this fast
    case 2: return 3;   // Tail Chase: steering
    case 3: return 2;   // Beat Drop: pressing
    case 6: return 3;   // Maze Runner: steering, and it repeats while held
    case 7: return 4;   // Cheese Snake: steering something that never stops
    default: return 3;  // Simon Squeak: pushing a direction
  }
}

// How long a game may take to show a push, in frames. Six is the rule (200 ms).
// The one exception is Simon Squeak: it deliberately spends its opening phrase
// listening (two lights at 0.62 s with a 0.18 s gap, 1.6 s in all) and ignores
// input until it is the player's turn. The review pushed at half a second in and
// saw nothing for 34 frames - which is the game working, not the game ignoring
// the stick. An exception in a table is honest; "fine" under a 6-frame promise
// was not.
int responseAllowance(uint8_t game) {
  switch (game) {
    case 4: return 48;  // Simon Squeak: the opening 1.6 s listen phrase
    default: return 6;
  }
}

// A person's reaction, in frames at 30 fps. The latch below models how long a
// decision is *held*; this models how long it takes to make the first one, and
// they are different mistakes. Without it a reflex game is measured with a
// 0 ms nervous system and always looks perfect.
constexpr int kReactionFrames = 9;   // 300 ms

uint32_t playWithLag(Harness& h, int lag, int maxFrames, int reaction = kReactionFrames) {
  // A person does not re-decide every 33 ms: they look, decide, and hold the
  // stick until it is clearly wrong. So the model samples a decision every `lag`
  // frames and holds it in between, rather than delaying each frame's decision -
  // which produced nonsense like "Simon Squeak scores 40" because a one-frame
  // push arrived after its own release.
  tama::Input latched;
  bool pendingPress = false;
  int frames = 0;
  const int hold = lag > 0 ? lag : 1;
  // The decisions still to arrive, oldest first: what the player *sees* now is
  // what they answer `reaction` frames from now.
  std::vector<tama::Input> inFlight;
  while (frames < maxFrames) {
    // Ask every frame, latch every `hold` frames. demoInput() keeps its own
    // frame counter (Nuzzle's autopilot counts calls to decide when to reverse),
    // so calling it only every fourth frame slowed the *autopilot* down by four
    // and made Nuzzle look unwinnable when it was the model that was broken.
    tama::Input want;
    if (!h.app.gameInputForTest(want)) break;
    inFlight.push_back(want);
    if (static_cast<int>(inFlight.size()) <= reaction) {
      h.frame(latched);   // nothing has arrived yet: the hand has not moved
      ++frames;
      if (h.app.gameOverForTest()) break;
      continue;
    }
    const tama::Input seen = inFlight.front();
    inFlight.erase(inFlight.begin());
    want = seen;
    if (frames % hold == 0) {
      latched = want;
      // A press is an edge: deliver it once, on the next frame, so a latched
      // button does not read as sixty presses a second.
      pendingPress = want.pressed;
      latched.button = want.button;
    }
    latched.pressed = pendingPress;
    pendingPress = false;
    h.frame(latched);
    ++frames;
    if (h.app.gameOverForTest()) break;
  }
  return h.app.lastScore();
}

// --- how it feels, measured ------------------------------------------------
// The probe answers "does it work". This answers "is it alive": how long a push
// takes to show, how much of the time the picture is doing something, how long
// the longest still stretch is, and whether the score arrives at a pace a person
// can feel. None of it is a substitute for playing the thing - it is how to find
// a game that is technically fine and feels dead without staring at it for
// twenty seconds.
struct Feel {
  int responseFrames = -1;    // push to a visible difference
  int alivePercent = 0;       // frames where the field changed at all
  int longestStill = 0;       // frames of nothing changing, back to back
  int firstScoreFrames = -1;  // until the number on screen moves
  int feedbackPercent = 0;    // frames where the HUD changed
  int petPercent = 0;         // frames where panel A, the rat, changed
  int seconds = 0;            // how long the run took
};

Feel measureFeel(uint8_t g) {
  Feel feel;

  // 1. A push, against a control doing nothing: the first frame the two differ
  // is the first frame the player could see their input.
  //
  // The two runs have to be captured one after the other, never interleaved:
  // makeMinigame() hands out a single shared instance, so two Apps playing the
  // same game are playing the *same* game object and their frames are identical
  // by construction. That is exactly what it did, and it reported that Maze
  // Runner ignores the stick when it answers in one frame.
  {
    const int warmup = static_cast<int>(tama::app::kGameIntro * 30.0f) + 15;
    const int kProbeFrames = 150;
    std::vector<uint32_t> idleHashes;
    {
      Harness idle;
      idle.start(g, 4242);
      Keys none;
      bool prev = false;
      for (int f = 0; f < warmup; ++f) idle.frame(toInput(none, prev));
      for (int f = 0; f < kProbeFrames; ++f) {
        idle.frame(toInput(none, prev));
        idleHashes.push_back(fieldHash(idle.bufB));
      }
    }
    // All four directions, then the button, and the smallest answer. One
    // direction may be a wall (Maze Runner's start cell can have no way right),
    // and Beat Drop is a button game that the stick is not supposed to affect -
    // asking only about the stick said "ignores the stick" about a game that
    // responds to every press.
    for (int d = 0; d < 5 && feel.responseFrames < 0; ++d) {
      Keys k;
      if (d == 0) k.right = true;
      if (d == 1) k.left = true;
      if (d == 2) k.up = true;
      if (d == 3) k.down = true;
      if (d == 4) k.button = true;
      Harness pushed;
      pushed.start(g, 4242);
      Keys none;
      bool prev = false;
      for (int f = 0; f < warmup; ++f) pushed.frame(toInput(none, prev));
      for (int f = 0; f < kProbeFrames; ++f) {
        pushed.frame(toInput(k, prev));
        if (fieldHash(pushed.bufB) != idleHashes[static_cast<size_t>(f)]) {
          feel.responseFrames = f + 1;
          break;
        }
      }
    }
  }

  // 2. A whole run played by the autopilot, sampled every frame.
  Harness h;
  h.start(g, 4242);
  std::vector<uint16_t> previous = h.bufB;
  int still = 0;
  int alive = 0;
  int feedback = 0;
  int frames = 0;
  const int intro = static_cast<int>(tama::app::kGameIntro * 30.0f);
  std::vector<uint16_t> previousHud = h.bufB;
  std::vector<uint16_t> previousPet = h.bufA;
  int petFrames = 0;
  while (frames < 60 * 30) {
    tama::Input want;
    if (!h.app.gameInputForTest(want)) break;
    h.frame(want);
    ++frames;
    if (frames > intro) {
      if (fieldDiff(previous, h.bufB) > 0) {
        ++alive;
        still = 0;
      } else {
        ++still;
        if (still > feel.longestStill) feel.longestStill = still;
      }
      if (hudDiff(previousHud, h.bufB) > 0) {
        ++feedback;
        if (feel.firstScoreFrames < 0) feel.firstScoreFrames = frames - intro;
      }
      if (panelDiff(previousPet, h.bufA) > 0) ++petFrames;
    }
    previous = h.bufB;
    previousHud = h.bufB;
    previousPet = h.bufA;
    if (h.app.gameOverForTest()) break;
  }
  const int played = frames > intro ? frames - intro : 1;
  feel.alivePercent = alive * 100 / played;
  feel.feedbackPercent = feedback * 100 / played;
  feel.petPercent = petFrames * 100 / played;
  feel.seconds = played / 30;
  return feel;
}

// --- the fight's bonus stage, which is not a Minigame ----------------------
// The fight is an App screen rather than a Minigame, so neither probe above can
// see it: the gate has been running over eight games with the newest one unseen.
// It needs its own because a timing gate raises a different question from the
// others - not "does the button do anything" but "can a hand hit this" - and the
// answer is a distribution over seeds, not one run.
//
// The models are the review's own, and they are the same shape as Beat Drop's
// autopilot, which is what makes the two comparable: Beat Drop pays 720 to a
// player who never misses, 648 (90%) to one whose stick weighs two frames, and
// 72 (10%) to 300 ms of reaction with no anticipation.
enum class BonusHand {
  OnGreen,    // presses while the marker is on the green
  OffGreen,   // presses while the marker is clearly away from it
  Mash,       // presses every other frame, timed or not
  Hold,       // holds the button down for the whole ten seconds
};

struct BonusPlay {
  int hits = 0;
  int misses = 0;
  int presses = 0;
  bool broke = false;
  uint8_t candy = 0;
};

// Walks the real app from the menu to the machine: the fight, the autopilot
// winning it, and the press that opens the bonus stage.
bool reachTheBonus(App& app) {
  using tama::app::FightPhase;
  auto press = [&]() {
    tama::Input in;
    in.pressed = true;
    app.tick(kDt, in);
  };
  press();   // home -> menu
  for (int i = 0; i < 10; ++i) {
    tama::Input in;
    in.y = -100;
    app.tick(kDt, in);
    app.tick(kDt, tama::Input{});
  }
  press();   // open the fight
  if (app.screen() != Screen::Fight) return false;
  press();   // start the round
  for (int i = 0; i < 30 * 70 && app.fight().phase() == FightPhase::Fight; ++i) {
    tama::Input in;
    if (!app.fight().demoInput(in)) break;
    app.tick(kDt, in);
  }
  if (app.fight().phase() != FightPhase::Won) return false;
  press();   // the win -> the machine
  return app.fight().phase() == FightPhase::Bonus;
}

BonusPlay playBonus(uint32_t seed, int reaction, int hold, BonusHand hand) {
  BonusPlay r;
  static App app;
  app.begin(seed);
  if (!reachTheBonus(app)) {
    r.hits = -1;
    return r;
  }
  std::vector<float> seen;   // the marker as it was `reaction` frames ago
  bool latched = false;
  bool prevPress = false;
  for (int f = 0; f < 30 * 14 && app.screen() == Screen::Fight; ++f) {
    seen.push_back(app.fight().bonusMarker());
    const size_t back = static_cast<size_t>(reaction);
    const float m = seen.size() > back ? seen[seen.size() - 1 - back] : seen.front();
    if (hand == BonusHand::OnGreen) {
      if (hold <= 0 || f % hold == 0) latched = std::fabs(m - 0.5f) < tama::app::kBonusGreen;
    } else if (hand == BonusHand::OffGreen) {
      if (hold <= 0 || f % hold == 0) latched = std::fabs(m - 0.5f) > 0.30f;
    } else if (hand == BonusHand::Mash) {
      latched = (f % 2) == 0;          // down, up, down: a fresh edge every other frame
    } else {
      latched = true;                  // held from the first frame, never let go
    }
    // The button is a level and `pressed` is its edge, which is how the stick
    // driver and the serial console both report it. Setting only `pressed` and
    // dropping `button` modelled a tap and not a hold: "hold" scored one hit
    // because the probe let go, not because the game ignored a held button.
    tama::Input in;
    in.button = latched;
    in.pressed = latched && !prevPress;
    if (in.pressed) ++r.presses;
    prevPress = latched;
    app.tick(kDt, in);
    if (app.screen() != Screen::Fight || app.fight().bonusFinished()) break;
  }
  r.hits = app.fight().bonusHits();
  r.misses = app.fight().bonusMisses();
  r.broke = app.fight().machineBroke();
  r.candy = app.fight().candyWon();
  return r;
}

// What each hand must be able to do. These are the floor, not the design: a
// perfect player must reach the top tier on every seed, a hand with weight must
// reach it on average, a slow-eyed player must lose sweets and not the payout,
// and mashing or holding must not be a way to win.
struct BonusVerdict {
  bool instantTopTier = true;
  bool handsTopTier = true;
  bool eyesSurvive = true;
  bool mashWrecks = true;
  bool holdIsOneHit = true;
  bool offGreenPaysNothing = true;
  bool reached = true;
};

int bonusProbe() {
  constexpr uint32_t kSeeds = 8;
  BonusVerdict v;
  struct Row {
    const char* name;
    const char* what;
    int lo, hi, presses, broke, candy;
    double mean;
  };
  Row rows[6] = {{"instant", "sees the frame, presses the green", 999, -1, 0, 0, 0, 0.0},
                 {"2f hand", "66 ms of stick weight", 999, -1, 0, 0, 0, 0.0},
                 {"9f eyes", "300 ms reaction, no anticipation", 999, -1, 0, 0, 0, 0.0},
                 {"off-green", "presses away from the green", 999, -1, 0, 0, 0, 0.0},
                 {"mash", "presses every other frame", 999, -1, 0, 0, 0, 0.0},
                 {"hold", "button held down all ten seconds", 999, -1, 0, 0, 0, 0.0}};
  const BonusHand hands[6] = {BonusHand::OnGreen, BonusHand::OnGreen, BonusHand::OnGreen,
                              BonusHand::OffGreen, BonusHand::Mash, BonusHand::Hold};
  const int reactions[6] = {0, 2, 9, 0, 0, 0};

  for (int k = 0; k < 6; ++k) {
    Row& row = rows[k];
    int sum = 0;
    for (uint32_t i = 0; i < kSeeds; ++i) {
      const BonusPlay r = playBonus(3 + i, reactions[k], 2, hands[k]);
      if (r.hits < 0) {
        v.reached = false;
        continue;
      }
      if (r.hits < row.lo) row.lo = r.hits;
      if (r.hits > row.hi) row.hi = r.hits;
      row.presses += r.presses;
      row.broke += r.broke ? 1 : 0;
      row.candy += r.candy;
      sum += r.hits;
    }
    row.mean = static_cast<double>(sum) / kSeeds;
    // The top tier only means anything if the cabinet is still standing: a run
    // that broke it earned three green hits and went home with nothing.
    if (k == 0 && (row.lo < tama::app::kSweetsForThree || row.broke > 0)) v.instantTopTier = false;
    if (k == 1 && (row.mean < tama::app::kSweetsForThree || row.broke > 0)) v.handsTopTier = false;
    if (k == 2 && row.broke > 0) v.eyesSurvive = false;
    if (k == 3 && row.hi != 0) v.offGreenPaysNothing = false;
    if (k == 4 && row.broke < static_cast<int>(kSeeds)) v.mashWrecks = false;
    if (k == 5 && (row.hi != 1 || row.broke > 0)) v.holdIsOneHit = false;
  }

  std::printf("%-10s %-35s %9s %8s %6s %6s  %s\n", "hand", "what it is", "green hits",
              "press/sd", "broke", "candy", "verdict");
  for (int k = 0; k < 6; ++k) {
    const Row& row = rows[k];
    bool ok = true;
    if (k == 0) ok = v.instantTopTier;
    if (k == 1) ok = v.handsTopTier;
    if (k == 2) ok = v.eyesSurvive;
    if (k == 3) ok = v.offGreenPaysNothing;
    if (k == 4) ok = v.mashWrecks;
    if (k == 5) ok = v.holdIsOneHit;
    char hits[24];
    std::snprintf(hits, sizeof hits, "%d-%d (%.1f)", row.lo, row.hi, row.mean);
    char broke[12];
    std::snprintf(broke, sizeof broke, "%d/%u", row.broke, static_cast<unsigned>(kSeeds));
    char candy[12];
    std::snprintf(candy, sizeof candy, "%.1f", static_cast<double>(row.candy) / kSeeds);
    std::printf("%-10s %-35s %9s %8.0f %6s %6s  %s\n", row.name, row.what, hits,
                static_cast<double>(row.presses) / kSeeds, broke, candy, ok ? "ok" : "FAIL");
  }
  std::printf(
      "\nA perfect player must reach the top tier (%u green hits) on every seed and a hand with\n"
      "66 ms of weight on average; 300 ms of reaction with no anticipation should lose sweets but\n"
      "keep the payout (it is the diagnostic, not the gate - it scores 10%% on Beat Drop too); and\n"
      "mashing or holding the button must not be a way to win, and a press away from the\n"
      "green must earn no sweet at all - it only dents the cabinet.\n",
      static_cast<unsigned>(tama::app::kSweetsForThree));
  if (!v.reached) {
    std::printf("FAIL: the autopilot never reached the bonus stage\n");
    return 1;
  }
  const bool ok = v.instantTopTier && v.handsTopTier && v.eyesSurvive && v.offGreenPaysNothing &&
                  v.mashWrecks && v.holdIsOneHit;
  std::printf("%s\n", ok ? "bonus stage: PASS" : "bonus stage: FAIL");
  return ok ? 0 : 1;
}

int indexOfGame(const char* name) {
  if (name == nullptr) return -1;
  for (uint8_t i = 0; i < kShortCount; ++i) {
    if (std::strcmp(name, kGameShort[i]) == 0) return i;
  }
  // also accept the real name, lowercased comparison of the first word
  for (uint8_t i = 0; i < tama::minigameCount(); ++i) {
    const char* real = tama::minigameName(i);
    if (strncasecmp(name, real, std::strlen(name)) == 0) return i;
  }
  return -1;
}

}  // namespace

int main(int argc, char** argv) {
  Harness h;

  // A table that has drifted from the game list is a segfault waiting for the
  // next game, so say so and stop instead.
  if (kShortCount != tama::minigameCount()) {
    std::fprintf(stderr, "kGameShort has %u names for %u games: add one\n",
                 static_cast<unsigned>(kShortCount),
                 static_cast<unsigned>(tama::minigameCount()));
    return 3;
  }

  const char* dumpGame = nullptr;
  const char* script = nullptr;
  bool both = false;
  bool probe = false;
  bool bonus = false;
  bool review = false;
  int atFrame = -1;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--dump") == 0 && i + 1 < argc) dumpGame = argv[++i];
    else if (std::strcmp(argv[i], "--script") == 0 && i + 1 < argc) script = argv[++i];
    else if (std::strcmp(argv[i], "--both") == 0) both = true;
    else if (std::strcmp(argv[i], "--probe") == 0) probe = true;
    else if (std::strcmp(argv[i], "--bonus") == 0) bonus = true;
    else if (std::strcmp(argv[i], "--review") == 0) review = true;
    else if (std::strcmp(argv[i], "--at") == 0 && i + 1 < argc) atFrame = std::atoi(argv[++i]);
    else if (std::strcmp(argv[i], "--list") == 0) {
      for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
        std::printf("%u %s\n", static_cast<unsigned>(g), tama::minigameName(g));
      }
      return 0;
    }
  }

  if (review) {
    // Thresholds are what "feels alive" means numerically, and they are stated
    // so a failure says which one broke rather than "it looks bad".
    std::printf("%-14s %5s %6s %6s %6s %6s %5s  %s\n", "game", "in", "alive", "still",
                "first", "hud", "pet", "verdict");
    std::printf("%-14s %5s %6s %6s %6s %6s %5s\n", "", "frm", "%", "frm", "frm", "%", "%");
    for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
      const Feel feel = measureFeel(g);
      std::string verdict;
      if (feel.alivePercent < 20) verdict += "dead picture; ";
      if (feel.longestStill > 12) verdict += "long still stretch; ";
      if (feel.responseFrames < 0) verdict += "ignores every input; ";
      else if (feel.responseFrames > responseAllowance(g)) verdict += "slow to answer input; ";
      if (feel.firstScoreFrames < 0 || feel.firstScoreFrames > 4 * 30) verdict += "no feedback early; ";
      if (verdict.empty()) verdict = "fine";
      std::printf("%-14s %5d %5d%% %6d %6d %5d%% %4d%%  %s\n", tama::minigameName(g),
                  feel.responseFrames, feel.alivePercent, feel.longestStill,
                  feel.firstScoreFrames, feel.feedbackPercent, feel.petPercent,
                  verdict.c_str());
    }
    std::printf("\nThresholds: a push shows within 6 frames (200 ms) - except while a game is\n"
                "deliberately listening, which is Simon Squeak's opening 1.6 s phrase (48\n"
                "frames; it measures 34). The picture changes on at least 20%% of frames,\n"
                "never for more than 12 frames at once (0.4 s), and the score moves within\n"
                "4 s. These are not fun - they are the floor below which a game looks broken\n"
                "even when it works. 'pet' is panel A: the rat should be moving while the\n"
                "game runs, because a pet that sits still is a pet you are not playing with.\n");
    return 0;
  }

  if (bonus) return bonusProbe();

  if (probe) {
    std::printf("%-14s %-32s %5s %6s %6s\n", "game",
                "field pixels moved by a push (idle removed)", "hands", "eyes", "perfect");
    for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
      // Past the instruction card first: the game is frozen while it is up, so
      // measuring before it clears reports that the stick moves nothing.
      const int warmup = static_cast<int>(tama::app::kGameIntro * 30.0f) + 15;
      // Input response: measure how much of the field a push actually moves.
      Harness probeH;
      probeH.start(g, 4242);
      Keys none;
      bool prev = false;
      for (int f = 0; f < warmup; ++f) probeH.frame(toInput(none, prev));
      // The control: six frames of doing nothing from the same start. Comparing
      // the two *end states* - idle against pushed - asks the question that
      // matters: did the push change anything, compared with doing nothing?
      // Subtracting pixel counts instead was wrong for a game that moves by
      // itself: Cheese Snake showed zero in every direction because its own
      // motion cancelled the number, which reads exactly like a dead stick.
      std::vector<uint16_t> idleEnd;
      int idleMoved = 0;
      {
        Harness ctl;
        ctl.start(g, 4242);
        for (int f = 0; f < warmup; ++f) ctl.frame(toInput(none, prev));
        const std::vector<uint16_t> idleBefore = ctl.bufB;
        bool p2 = false;
        for (int f = 0; f < 6; ++f) ctl.frame(toInput(none, p2));
        idleMoved = fieldDiff(idleBefore, ctl.bufB);
        idleEnd = ctl.bufB;
      }
      int moved[4] = {0, 0, 0, 0};
      for (int d = 0; d < 4; ++d) {
        Harness one;
        one.start(g, 4242);
        for (int f = 0; f < warmup; ++f) one.frame(toInput(none, prev));
        Keys k;
        if (d == 0) k.left = true;
        if (d == 1) k.right = true;
        if (d == 2) k.up = true;
        if (d == 3) k.down = true;
        bool p2 = false;
        for (int f = 0; f < 6; ++f) one.frame(toInput(k, p2));
        moved[d] = fieldDiff(idleEnd, one.bufB);
      }
      // Two models, because they fail differently and only one of them is fair
      // to every kind of game. "hands" is a person who sees instantly but whose
      // stick has weight: fair to all five. "slow eyes" adds 300 ms of reaction
      // with no anticipation, which is fatal for steering games no matter how
      // well they are designed - so it is a diagnostic, not a gate. A reflex
      // game is the one place it is the number that matters.
      Harness slow;
      slow.start(g, 4242);
      const uint32_t lagScore = playWithLag(slow, humanHoldFrames(g), 60 * 30, 0);
      Harness slowEyes;
      slowEyes.start(g, 4242);
      const uint32_t reactionScore = playWithLag(slowEyes, humanHoldFrames(g), 60 * 30);
      char resp[80];
      std::snprintf(resp, sizeof resp, "l=%d r=%d u=%d d=%d idle=%d", moved[0], moved[1],
                    moved[2], moved[3], idleMoved);
      Harness fast;
      fast.start(g, 4242);
      // Reaction 0: the baseline this is measured against is a perfect run,
      // not a fast human one.
      const uint32_t perfect = playWithLag(fast, 1, 60 * 30, 0);
      std::printf("%-14s %-32s %5u %6u  %6u\n", tama::minigameName(g), resp,
                  static_cast<unsigned>(lagScore), static_cast<unsigned>(reactionScore),
                  static_cast<unsigned>(perfect));
    }
    return 0;
  }

  if (dumpGame != nullptr) {
    const int g = indexOfGame(dumpGame);
    if (g < 0) {
      std::fprintf(stderr, "unknown game '%s' (try --list)\n", dumpGame);
      return 2;
    }
    h.start(static_cast<uint8_t>(g), 777);
    // A little idle time first, so the game is not showing its opening frame.
    Keys none;
    bool prev = false;
    const int warm = atFrame > 0 ? atFrame : 20;
    for (int f = 0; f < warm; ++f) h.frame(toInput(none, prev));
    if (script != nullptr) runScript(h, script);
    dumpFrame(h, both);
    return 0;
  }

  // --- interactive ----------------------------------------------------------
  termios old{};
  tcgetattr(STDIN_FILENO, &old);
  termios raw = old;
  raw.c_lflag &= ~(ICANON | ECHO);
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 0;
  tcsetattr(STDIN_FILENO, TCSANOW, &raw);

  h.start(0, 2024);
  Held held;
  bool prevButton = false;
  std::fputs("\x1b[2J", stdout);

  bool running = true;
  while (running) {
    // keys
    for (int k = readKey(); k >= 0; k = readKey()) {
      Keys kk;
      applyKey(k, kk);
      if (kk.quit) running = false;
      if (kk.restart) h.loadGame();
      if (kk.pickGame >= 0 && kk.pickGame < static_cast<int>(tama::minigameCount())) {
        h.game = static_cast<uint8_t>(kk.pickGame);
        h.loadGame();
      }
      held.see(k);
    }
    held.tick();

    Keys k;
    k.left = held.on('a') || held.on('A');
    k.right = held.on('d') || held.on('D');
    k.up = held.on('w') || held.on('W');
    k.down = held.on('s') || held.on('S');
    k.button = held.on(' ');
    const tama::Input in = toInput(k, prevButton);
    h.frame(in);

    std::string out = "\x1b[H";
    std::string panel;
    renderPanels(h.bufA.data(), h.bufB.data(), false, panel);
    out += panel;
    char status[160];
    std::snprintf(status, sizeof status,
                  "%s  score %lu  [1-8] game  [r] restart  [q] quit  arrows/WASD move  "
                  "space act\n",
                  tama::minigameName(h.game),
                  static_cast<unsigned long>(h.app.lastScore()));
    out += status;
    std::fputs(out.c_str(), stdout);
    std::fflush(stdout);

    timespec ts{0, 33 * 1000 * 1000};
    nanosleep(&ts, nullptr);
  }

  tcsetattr(STDIN_FILENO, TCSANOW, &old);
  std::fputs("\x1b[2J\x1b[H", stdout);
  return 0;
}
