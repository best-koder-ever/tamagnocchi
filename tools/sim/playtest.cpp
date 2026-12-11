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
//   build/playtest                 # play: arrows/WASD, space, 1-5, r, q
//   build/playtest --dump cheese   # one frame of a game, as text
//   build/playtest --script cheese "r:60 u:8 r:8"   # drive it, then dump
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
                                  "whisker", "maze", "snake"};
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
  int atFrame = -1;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--dump") == 0 && i + 1 < argc) dumpGame = argv[++i];
    else if (std::strcmp(argv[i], "--script") == 0 && i + 1 < argc) script = argv[++i];
    else if (std::strcmp(argv[i], "--both") == 0) both = true;
    else if (std::strcmp(argv[i], "--probe") == 0) probe = true;
    else if (std::strcmp(argv[i], "--at") == 0 && i + 1 < argc) atFrame = std::atoi(argv[++i]);
    else if (std::strcmp(argv[i], "--list") == 0) {
      for (uint8_t g = 0; g < tama::minigameCount(); ++g) {
        std::printf("%u %s\n", static_cast<unsigned>(g), tama::minigameName(g));
      }
      return 0;
    }
  }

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
                  "%s  score %lu  [1-5] game  [r] restart  [q] quit  arrows/WASD move  "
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
