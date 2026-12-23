#include "app/fight.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app/fighters.h"
#include "gfx/hud.h"
#include "gfx/sprite.h"

namespace tama {
namespace app {
namespace {

// Same rule as the rest of the toy: white, near-white or a saturated accent, and
// never a mid-grey, because these panels lose the mid-tones first.
constexpr uint16_t kBg = gfx::rgb565(18, 16, 26);
constexpr uint16_t kInk = gfx::rgb565(255, 255, 255);
constexpr uint16_t kDim = gfx::rgb565(206, 206, 220);
constexpr uint16_t kAccent = gfx::rgb565(255, 214, 110);
constexpr uint16_t kGood = gfx::rgb565(150, 255, 170);
constexpr uint16_t kWarn = gfx::rgb565(255, 200, 120);
constexpr uint16_t kSky = gfx::rgb565(44, 34, 72);
constexpr uint16_t kSkyLow = gfx::rgb565(96, 60, 108);
constexpr uint16_t kFloor = gfx::rgb565(120, 92, 120);
constexpr uint16_t kPoster = gfx::rgb565(255, 120, 140);
constexpr uint16_t kPoster2 = gfx::rgb565(120, 214, 255);

// One table, used both by the payout and by the line that tells the player what
// stopping now is worth, so the promise on screen cannot drift from the payout.
uint8_t sweetsFor(uint8_t timedHits) {
  if (timedHits >= kSweetsForThree) return kMaxSweets;
  if (timedHits >= kSweetsForTwo) return kMaxSweets - 1;
  if (timedHits >= kSweetsForOne) return kMaxSweets - 2;
  return 0;
}

constexpr int16_t kArenaLeft = 16;     // how far either fighter may walk
constexpr int16_t kArenaRight = 112;
constexpr float kGravity = 420.0f;
constexpr float kJumpSpeed = 150.0f;

constexpr float kPunchReach = 26.0f;   // centre to centre
constexpr float kPunchWindow = 0.13f;  // how long the fist is out and dangerous
constexpr float kPunchCooldown = 0.36f;
// A minute. The request was "the match ends in 1 min max ... then the one with
// most health wins", which is also the arcade convention this game is imitating.
constexpr float kRoundSeconds = 60.0f;
constexpr uint8_t kPunchDamage = 3;
constexpr uint8_t kSpecialDamage = 26;
constexpr uint8_t kMeterPerHit = 12;
// His only offence: a flail worth a sixtieth of her health. Weak on purpose -
// he is a nuisance, not a boss.
// The swipe he takes as he goes past is not a decoration: measured, it is where
// most of his damage came from, because he is bolting for 43% of the round and
// has only 13.6% of it free to do anything else. It is the hit-and-run that makes
// him a nuisance rather than a fleeing child.
constexpr uint8_t kFoeSwipeDamage = 5;
// The deliberate swing's damage (kFoeHitDamage) lives in the header, because the
// toy car is priced against it: twice a punch.
// Shorter than her 0.36 s punch cooldown on purpose: at a third of a second the
// wind-up was interrupted by her next punch almost every time he started one, so
// "being hit cancels his swing" quietly became "he never swings".
constexpr float kFoeWindup = 0.18f;
constexpr float kFoeReach = 30.0f;          // centre to centre, a little longer than hers
// Between swings, in seconds. He is in punching distance most of the round, so
// the cooldown is the only thing pacing him. The first pass of the second round
// of work was 4.5-6.5 s, which measured 3-4 swings and 36 of her 170 health gone:
// too polite. The second pass was 2.2-3.2 s, which measured 4.3 swings a round;
// asked for "30% more aggressive", and these are that 30% taken off the clock.
constexpr float kFoeAttackCoolFast = 1.5f;
constexpr float kFoeAttackCoolSlow = 2.2f;
// How long he is willing to wait for her to leave an opening before he swings
// anyway, in seconds past the end of his cooldown. Cut with the cooldown, or the
// same 30% would be eaten straight back up again.
constexpr float kFoePatience = 0.55f;
// How far he gives ground after landing one, in seconds of his walking speed.
constexpr float kFoeBackOff = 0.35f;

// Comic words float wherever the hit happened, and a hit next to an edge put
// half a word off the panel. One pixel in from the border, because the outline
// is drawn a pixel out in every direction.
int16_t keepOnPanel(int16_t x, const char* text, uint8_t scale) {
  const int16_t w = gfx::textWidth(text, scale);
  if (x + w > gfx::kPanelWidth - 1) x = static_cast<int16_t>(gfx::kPanelWidth - 1 - w);
  if (x < 1) x = 1;
  return x;
}

const char* const kWords[] = {"WHAM!", "BONK!", "POW!", "OOPS!", "THWAP!", "BOP!"};
constexpr uint8_t kWordCount = sizeof(kWords) / sizeof(kWords[0]);

// A five-pointed star, for the ring that orbits a dizzy head. Drawn as two
// overlapping triangles, which at 3 px reads exactly like a star.
void star(gfx::Canvas& c, int16_t cx, int16_t cy, int16_t r, uint16_t colour) {
  c.triangle(cx, static_cast<int16_t>(cy - r), static_cast<int16_t>(cx - r / 2),
             static_cast<int16_t>(cy + r), static_cast<int16_t>(cx + r / 2),
             static_cast<int16_t>(cy + r), colour);
  c.triangle(cx, static_cast<int16_t>(cy + r), static_cast<int16_t>(cx - r / 2),
             static_cast<int16_t>(cy - r), static_cast<int16_t>(cx + r / 2),
             static_cast<int16_t>(cy - r), colour);
}

// The three bright colours the shelves and the candy counter use, and the dark
// one an empty socket is drawn in.
const uint16_t kSweetColours[3] = {kAccent, kGood, kPoster2};
const uint16_t kSweetOff = gfx::rgb565(72, 68, 96);

// A cabinet drawn small for panel B: a window of shelves, a coin slot and a
// flap. It is the label for the machine's health bar - the word "machine" was
// the previous one.
void cabinetIcon(gfx::Canvas& c, int16_t x, int16_t y, bool wrecked) {
  const uint16_t frame = wrecked ? kWarn : kInk;
  c.frameRect(x, y, 16, 18, frame);
  c.rect(x + 2, y + 2, 12, 8, kBg);
  if (wrecked) {
    c.line(x + 2, y + 2, x + 13, y + 9, kWarn);
    c.line(x + 13, y + 2, x + 2, y + 9, kWarn);
  } else {
    c.rect(x + 3, y + 3, 4, 2, kPoster);
    c.rect(x + 9, y + 3, 4, 2, kGood);
    c.rect(x + 3, y + 6, 4, 2, kPoster2);
    c.rect(x + 9, y + 6, 4, 2, kAccent);
  }
  c.rect(x + 3, y + 12, 10, 4, frame);
  c.rect(x + 4, y + 13, 8, 2, kBg);
}

// Calvin's toy car: red, bright, outlined, and the only thing in the toy that
// flies. It is drawn big on purpose - a projectile the player cannot see is the
// same as one they cannot dodge. `dir` is +1 nose-right and -1 nose-left; `tilt`
// is -1 with the nose up and +1 with the nose down, which is the whole of the
// arc reading as a throw rather than as a sprite sliding along a line.
void toyCar(gfx::Canvas& c, int16_t x, int16_t y, int16_t dir, float tilt) {
  const uint16_t body = gfx::rgb565(250, 72, 84);
  const uint16_t belly = gfx::rgb565(176, 30, 52);
  const uint16_t glass = gfx::rgb565(180, 236, 255);
  // A grey-blue rather than a black: at this size a black tyre and the outline
  // round it are the same colour on this panel, and the wheel simply vanished.
  const uint16_t tyre = gfx::rgb565(72, 72, 104);
  // Three bands rather than a rotation matrix: at 21x17, a band lifted by its
  // own distance from the middle is all the tilt the eye needs.
  const auto lift = [&](int16_t off) {
    return static_cast<int16_t>(roundf(static_cast<float>(off) * tilt * 0.35f));
  };
  // One slab of the car, from `a` to `b` px along the nose and `top`..`bot` px
  // from its middle, lifted by where it sits.
  const auto slab = [&](int16_t a, int16_t b, int16_t top, int16_t bot, uint16_t colour) {
    const int16_t xa = static_cast<int16_t>(x + dir * a);
    const int16_t xb = static_cast<int16_t>(x + dir * b);
    const int16_t left = xa < xb ? xa : xb;
    const int16_t wide = static_cast<int16_t>((xa < xb ? xb - xa : xa - xb) + 1);
    const int16_t mid = static_cast<int16_t>((a + b) / 2);
    c.rect(left, static_cast<int16_t>(y + lift(mid) + top), wide,
           static_cast<int16_t>(bot - top + 1), colour);
  };
  // The roof first, so the body sits over its bottom edge.
  slab(-6, 4, -9, -3, kOutline);
  slab(-5, 3, -8, -4, body);
  slab(-2, 2, -8, -6, glass);
  // Then the body: the outline band, then the colour, then the dark sill.
  slab(-10, 10, -4, 3, kOutline);
  slab(-9, 9, -3, 2, body);
  slab(-9, 9, 2, 2, belly);
  // The stripe along the door, the headlight on the nose.
  slab(-7, 6, 0, 0, kInk);
  c.pixel(static_cast<int16_t>(x + dir * 8), static_cast<int16_t>(y + lift(8) - 1), kAccent);
  // Two fat wheels, dark rims, a white hub each: the one detail that makes it a
  // car and not a brick.
  for (int16_t off = -5; off <= 5; off += 10) {
    const int16_t cx = static_cast<int16_t>(x + dir * off);
    const int16_t cy = static_cast<int16_t>(y + lift(off) + 4);
    c.ellipse(cx, cy, 4, 4, kOutline);
    c.ellipse(cx, cy, 3, 3, tyre);
    c.pixel(cx, cy, kInk);
  }
}

uint16_t healthColour(int health) {
  return health > 55 ? kGood : (health > 25 ? kWarn : kInk);
}

// A bar with a frame, a fill and a tick at the half. Drawn everywhere in this
// file, so it is one function.
void bar(gfx::Canvas& c, int16_t x, int16_t y, int16_t w, int16_t h, float fraction,
         uint16_t fill, bool rightAligned = false) {
  if (fraction < 0.0f) fraction = 0.0f;
  if (fraction > 1.0f) fraction = 1.0f;
  c.frameRect(x, y, w, h, kDim);
  const int16_t inner = static_cast<int16_t>((w - 2) * fraction);
  if (inner > 0) {
    if (rightAligned) {
      c.rect(static_cast<int16_t>(x + w - 1 - inner), static_cast<int16_t>(y + 1), inner,
             static_cast<int16_t>(h - 2), fill);
    } else {
      c.rect(static_cast<int16_t>(x + 1), static_cast<int16_t>(y + 1), inner,
             static_cast<int16_t>(h - 2), fill);
    }
  }
}

void centred(gfx::Canvas& c, const char* text, int16_t cx, int16_t y, uint16_t colour,
             uint8_t scale) {
  gfx::drawTextCentred(c, text, cx, y, colour, scale);
}

// The same, outlined: over the arena the background is a picture, not a flat
// colour, and an unoutlined word over the machine or a wall band is the
// "just about legible" failure these panels punish.
void centredOutline(gfx::Canvas& c, const char* text, int16_t cx, int16_t y, uint16_t colour,
                    uint8_t scale) {
  gfx::drawTextOutlined(c, text, static_cast<int16_t>(cx - gfx::textWidth(text, scale) / 2), y,
                        colour, kBg, scale);
}

}  // namespace

uint32_t Fight::rand() {
  // xorshift32: deterministic from the seed, so a test can replay a match.
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

float Fight::range01() { return static_cast<float>(rand() % 1000) / 1000.0f; }

void Fight::begin(uint32_t seed) {
  rng_ = seed ? seed : 1;
  phase_ = FightPhase::Title;
  phaseTime_ = 0.0f;
  sisHealth_ = kMaxHealth;
  foeHealth_ = kMaxHealth;
  meter_ = 0;
  combo_ = 0;
  comboTime_ = 0.0f;
  hits_ = 0;
  anim_ = 0.0f;
  foeAnim_ = 0.0f;
  flash_ = 0.0f;
  shake_ = 0.0f;
  queued_ = Sfx::Count;
  sisMood_ = Sis::Focused;
  foeMood_ = Foe::Smirk;
  sisX_ = 38.0f;
  foeX_ = 92.0f;
  sisY_ = 0.0f;
  foeY_ = 0.0f;
  sisVy_ = 0.0f;
  foeVy_ = 0.0f;
  foeSquash_ = 1.0f;
  foeStun_ = 0.0f;
  foeDizzy_ = 0.0f;
  foeBolt_ = 0.0f;
  foeTired_ = 0.0f;
  foeLeapCool_ = 0.0f;
  foeSwipe_ = 0.0f;
  hitsSinceBolt_ = 0;
  foeTaunt_ = 0.0f;
  foeDecision_ = 0.6f;
  foeWindup_ = 0.0f;
  foeSwing_ = 0.0f;
  sisHitsTaken_ = 0;
  sisRage_ = 0.0f;
  sisHurtFace_ = 0.0f;
  foeCarCool_ = 0.0f;
  foeCarWindup_ = 0.0f;
  carT_ = -1.0f;
  carFromX_ = carToX_ = foeX_;
  carThrows_ = 0;
  // Long enough that he is not already winding up as the round starts: the first
  // swing should be a reaction to the fight, not a greeting.
  foeAttackCool_ = 1.5f;
  swings_ = 0;
  endedOnClock_ = false;
  punchCooldown_ = 0.0f;
  sisPunching_ = false;
  sisPunchTime_ = 0.0f;
  sisDucking_ = false;
  for (uint8_t i = 0; i < kMaxComicWords; ++i) words_[i] = ComicWord{};
}

void Fight::startRound() {
  phase_ = FightPhase::Fight;
  phaseTime_ = 0.0f;
  roundLeft_ = kRoundSeconds;
  sisHealth_ = kMaxHealth;
  foeHealth_ = kMaxHealth;
  meter_ = 0;
  combo_ = 0;
  hits_ = 0;
  sisX_ = 38.0f;
  foeX_ = 92.0f;
  sisY_ = foeY_ = 0.0f;
  sisVy_ = foeVy_ = 0.0f;
  foeStun_ = foeDizzy_ = foeTaunt_ = 0.0f;
  foeSquash_ = 1.0f;
  foeMood_ = Foe::Smirk;
  sisMood_ = Sis::Focused;
  foeDecision_ = 0.7f;
  foeWindup_ = 0.0f;
  foeSwing_ = 0.0f;
  sisHitsTaken_ = 0;
  sisRage_ = 0.0f;
  sisHurtFace_ = 0.0f;
  // The car is not the opening move: the first exchange is fists, and the first
  // throw is a couple of seconds in.
  foeCarCool_ = 2.5f;
  foeCarWindup_ = 0.0f;
  carT_ = -1.0f;
  carLand_ = 0.0f;
  carThrows_ = 0;
}

void Fight::comicWord(float x, float y) {
  ComicWord& w = words_[nextWord_];
  nextWord_ = static_cast<uint8_t>((nextWord_ + 1) % kMaxComicWords);
  snprintf(w.text, sizeof w.text, "%s", kWords[rand() % kWordCount]);
  w.x = x;
  w.y = y;
  w.age = 0.0f;
  w.life = 0.7f;
}

void Fight::punch(bool special) {
  // Symmetric: she turns to face him, so a brother on her left is just as
  // hittable as one on her right. The old test only looked right, which meant a
  // player who had walked past him punched the air at point-blank range.
  const bool inRange = fabsf(foeX_ - sisX_) <= kPunchReach && foeY_ < 30.0f;
  sisPunchTime_ = kPunchWindow;
  punchCooldown_ = special ? 0.5f : kPunchCooldown;
  sisMood_ = special ? Sis::Yell : (inRange ? Sis::Focused : Sis::Annoyed);
  // A punch does not wipe the scowl off her face: while she is still cross about
  // his hit, that is the face - except for the yell of the big smack itself.
  if (sisRage_ > 0.0f && sisMood_ != Sis::Yell) sisMood_ = rageMood();
  // And neither does it wipe the wince: the hit is still the newest thing that
  // happened to her.
  if (sisHurtFace_ > 0.0f) sisMood_ = Sis::Hurt;

  if (special) {
    flash_ = 0.16f;
    shake_ = 6.0f;
    if (inRange) {
      hitFoe(kSpecialDamage, 46.0f);
      foeDizzy_ = 1.6f;
      comicWord(sisX_ + 22.0f, 86.0f);
      comicWord(sisX_ + 8.0f, 70.0f);
    } else {
      // a whiffed special still costs the meter, or there would be no reason to
      // time it
      // MISS! and nothing else: this used to call comicWord() first and then
      // overwrite the ring slot, so a whiff announced WHAM! and MISS! together.
      queued_ = Sfx::Special;   // the big one going off, just into nothing
      snprintf(words_[nextWord_].text, sizeof words_[nextWord_].text, "%s", "MISS!");
      words_[nextWord_].x = sisX_ + 16.0f;
      words_[nextWord_].y = 104.0f;
      words_[nextWord_].age = 0.0f;
      words_[nextWord_].life = 0.7f;
      nextWord_ = static_cast<uint8_t>((nextWord_ + 1) % kMaxComicWords);
    }
    meter_ = 0;
    return;
  }

  if (inRange) {
    hitFoe(kPunchDamage, 30.0f);
    comicWord(foeX_ - 4.0f, 96.0f);
  } else {
    queued_ = Sfx::Count;   // a whiff is silent; the animation says it
  }
}

void Fight::hitFoe(uint8_t damage, float push) {
  if (foeHealth_ > damage) {
    foeHealth_ = static_cast<uint8_t>(foeHealth_ - damage);
  } else {
    foeHealth_ = 0;
  }
  ++hits_;
  lastHitSide_ = foeX_ >= sisX_ ? 1 : -1;

  // Combo: every hit inside a short window adds one. The window is generous
  // because the point is to be told you are doing well, not to gate anything.
  comboTime_ = 0.9f;
  if (combo_ < 99) ++combo_;

  // A punch that lands while he is running does not stop him. A stun here froze
  // the chase solid: she punched on a quarter-second beat during the grace
  // window, so each hit put him back in 0.34 s of stun and he stood still through
  // the whole bolt. Clipping him costs him health and keeps him going, which is
  // what makes the chase a chase.
  const bool stillRunning = foeBolt_ > 0.0f;
  if (!stillRunning) {
    foeVx_ = push;
    if (damage >= kSpecialDamage) {
      foeVy_ = 90.0f;   // the special launches him
    }
    foeStun_ = 0.34f;
    foeSquash_ = 1.35f;
    // Being punched cancels the swing he was winding up - and the arm he has
    // already thrown out: otherwise he stands there being hit and finishes the
    // punch anyway, which reads as him ignoring the player entirely.
    foeWindup_ = 0.0f;
    foeSwing_ = 0.0f;
    // The car he is holding over his head goes down with the swing: catching him
    // winding up the throw is the reward for closing the distance. The car that
    // is already in the air is not his any more and keeps flying.
    if (foeCarWindup_ > 0.0f) {
      foeCarWindup_ = 0.0f;
      foeCarCool_ = 1.5f;
    }
    // The face is the joke: always the most extreme reaction, never a small wince.
    foeMood_ = damage >= kSpecialDamage ? Foe::Shocked : Foe::Surprised;
  } else if (damage >= kSpecialDamage) {
    foeVy_ = 90.0f;
  }

  bool justBolted = false;
  // Bolting is decided here, at the end, so it can overwrite the ordinary
  // knock-back and the stun. Before, it was set first and then trampled: the
  // bolt opened with him standing still for half a second, which the frame trace
  // showed plainly.
  if (foeBolt_ > kBoltSeconds - kBoltGrace) {
    // Inside the grace window he is still springing clear: the punch hurts, but
    // it cannot end the bolt. Without this he bolts from arm's length - she just
    // punched him, so she is in arm's length - and the next punch lands before
    // the chase starts.
  } else if (foeBolt_ > 0.0f) {
    // Caught him mid-bolt. The reward for the chase, and what stops the running
    // away from being something the player just waits out.
    foeBolt_ = 0.0f;
    foeTired_ = kFoeTiredSeconds;
    snprintf(words_[nextWord_].text, sizeof words_[nextWord_].text, "%s", "GOTCHA!");
    words_[nextWord_].x = foeX_;
    words_[nextWord_].y = 66.0f;
    words_[nextWord_].age = 0.0f;
    words_[nextWord_].life = 0.8f;
    nextWord_ = static_cast<uint8_t>((nextWord_ + 1) % kMaxComicWords);
  } else if (++hitsSinceBolt_ >= kHitsToBolt) {
    hitsSinceBolt_ = 0;
    foeBolt_ = kBoltSeconds;
    foeLeapCool_ = 0.0f;
    // He is not being knocked back, he is leaving.
    const float away = foeX_ >= sisX_ ? 1.0f : -1.0f;
    const float room = away > 0.0f ? kArenaRight - foeX_ : foeX_ - kArenaLeft;
    // Up and over. The spring is steeper than it is long on purpose: at 150 px/s
    // across he reached her while still only 18 px up, the "he cannot walk
    // through her" clamp caught him, and he stopped dead 16 px to her left with
    // his velocity zeroed - which is what the frame trace showed.
    foeVx_ = (room > 24.0f ? away : -away) * 110.0f;   // away, unless away is a wall
    foeVy_ = 230.0f;
    foeStun_ = 0.0f;
    // A taunt that was already running held him for half a second before the run
    // started: the taunt branch returns before the bolt branch does anything.
    foeTaunt_ = 0.0f;
    foeDizzy_ = 0.0f;
    foeSquash_ = 1.0f;
    foeMood_ = Foe::Shocked;
    snprintf(words_[nextWord_].text, sizeof words_[nextWord_].text, "%s", "ZOOM!");
    words_[nextWord_].x = foeX_;
    words_[nextWord_].y = 62.0f;
    words_[nextWord_].age = 0.0f;
    words_[nextWord_].life = 0.7f;
    nextWord_ = static_cast<uint8_t>((nextWord_ + 1) % kMaxComicWords);
    justBolted = true;
  }
  meter_ = static_cast<uint8_t>(meter_ + kMeterPerHit > 100 ? 100 : meter_ + kMeterPerHit);
  // The hit sound is decided here and nowhere else. punch() set one too - before
  // this call for the special, after it for an ordinary punch - so a landing
  // special played the ordinary bonk, a missed one played the big sound, and the
  // whoosh below was overwritten only half the time. Bonk stays as Calvin's
  // noise, the sound of him landing one on her.
  queued_ = damage >= kSpecialDamage ? Sfx::Special : Sfx::Punch;
  if (justBolted) {
    // The punch sound is for the punch. Set inside the trigger above, it was
    // overwritten by this line half a page later, so the one moment the whole
    // chase hangs on sounded exactly like every other hit.
    queued_ = Sfx::Boing;
  }
}

void Fight::tickEffects(float dt) {
  for (uint8_t i = 0; i < kMaxComicWords; ++i) {
    if (words_[i].life <= 0.0f) continue;
    words_[i].age += dt;
    words_[i].y -= dt * 26.0f;
    if (words_[i].age >= words_[i].life) words_[i].life = 0.0f;
  }
  if (comboTime_ > 0.0f) {
    comboTime_ -= dt;
    if (comboTime_ <= 0.0f) combo_ = 0;
  }
  if (flash_ > 0.0f) flash_ -= dt;
  if (shake_ > 0.0f) shake_ -= dt * 24.0f;
  if (sisHurtFlash_ > 0.0f) sisHurtFlash_ -= dt;
  if (carLand_ > 0.0f) carLand_ -= dt;
  // The face of the hit, and then what she thinks of it: the same pattern her
  // punch uses. The face is done either way, so it is not clipped to the round.
  if (sisHurtFace_ > 0.0f) {
    sisHurtFace_ -= dt;
    if (sisHurtFace_ <= 0.0f) sisMood_ = rageMood();
  }
  // The cross fades on its own, so a player who peeks at her face after the
  // round sees the ordinary one again.
  if (phase_ == FightPhase::Fight && sisRage_ > 0.0f) {
    sisRage_ -= dt;
    if (sisRage_ <= 0.0f) {
      sisRage_ = 0.0f;
      sisHitsTaken_ = 0;
      // Not while the hit itself is still on her face: that one ends by calling
      // rageMood() itself, a frame or two later.
      if (sisMood_ == Sis::Annoyed || sisMood_ == Sis::Furious) sisMood_ = Sis::Focused;
    }
  }
}

// The one place that decides what it looks like when Calvin lands one: her
// health, the white impact, the comic word, and - the point of this - her face.
// The hit comes first (eyes shut, mouth open), then the cross she is about to
// become: one hit is Annoyed; a second inside kSisRageSeconds is Furious.
void Fight::takeSisHit(uint8_t damage, float wordX, float wordY) {
  sisHealth_ = static_cast<uint8_t>(sisHealth_ > damage ? sisHealth_ - damage : 0);
  sisHurtFlash_ = 0.25f;
  ++sisHitsTaken_;
  sisRage_ = kSisRageSeconds;
  sisHurtFace_ = kSisHurtFace;
  sisMood_ = Sis::Hurt;
  comicWord(wordX, wordY);
  queued_ = Sfx::Bonk;
}

Sis Fight::rageMood() const {
  if (sisRage_ <= 0.0f) return Sis::Focused;
  return sisHitsTaken_ >= kSisHitsToFury ? Sis::Furious : Sis::Annoyed;
}

void Fight::tickFoe(float dt) {
  // Time passes whether or not he can act. This used to sit below the stun and
  // bolt branches, both of which return: he was stunned for a quarter of the
  // round and running for a third of it, so a five-second cooldown took twenty
  // seconds of wall clock to expire and he managed 1.7 swings a round.
  //
  // Unconditional, including past zero: the patience rule below is `cool < -0.8`,
  // and while this stopped at zero that rule could never be true. Measured, he
  // then never threw a single swing at a player who did not punch - which is
  // exactly the case the patience rule was written for.
  foeAttackCool_ -= dt;
  // The arm coming back in. Decremented here, with the other clocks, so it runs
  // down while he is stunned, bolting or anything else.
  if (foeSwing_ > 0.0f) foeSwing_ -= dt;

  // The toy car, which is not his any more once it has left his hand. It is
  // flown above every branch below that returns early - a car in the air while
  // he is stunned or bolting is exactly the case a player would call a bug.
  if (foeCarCool_ > 0.0f) foeCarCool_ -= dt;
  if (carT_ >= 0.0f) {
    carT_ += dt;
    if (carT_ >= kCarFlight) {
      // Touchdown, and the only moment it can hurt her. The ring on the floor is
      // the hit box, which is what makes the telegraph honest: the ring is drawn
      // for the whole 1.7 s and it is the one place the car is dangerous, so a
      // player who is not standing on it is safe and knows it.
      carT_ = -1.0f;
      carLand_ = kCarLand;
      carLandX_ = carToX_;
      if (sisHealth_ > 0 && fabsf(sisX_ - carToX_) < kCarReach) {
        takeSisHit(kCarDamage, carToX_ + 2.0f, 88.0f);
      } else {
        // Missed. It rattles on the floor, which is the sound of the dodge
        // having worked.
        queued_ = Sfx::Blip;
      }
    }
  }
  // The telegraph, counted down here for the same reason as the flight: a throw
  // he is committed to does not stop because he was punched, tripped or is
  // halfway through running away.
  if (foeCarWindup_ > 0.0f) {
    foeCarWindup_ -= dt;
    if (foeCarWindup_ <= 0.0f) {
      carFromX_ = foeX_;
      carT_ = 0.0f;
      ++carThrows_;
      foeCarCool_ = kCarCool + range01() * 2.0f;
      queued_ = Sfx::Boing;
    }
  }
  if (foeStun_ > 0.0f) {
    foeVx_ *= (1.0f - dt * 6.0f);
    foeStun_ -= dt;
    foeSquash_ += (1.0f - foeSquash_) * (dt * 9.0f);
    // the bounce off the floor while he is still travelling
    foeX_ += foeVx_ * dt;
    foeVx_ *= (1.0f - dt * 5.0f);
    if (foeX_ < kArenaLeft) { foeX_ = kArenaLeft; foeVx_ = -foeVx_ * 0.4f; }
    if (foeX_ > kArenaRight) { foeX_ = kArenaRight; foeVx_ = -foeVx_ * 0.4f; }
    if (foeY_ > 0.0f || foeVy_ > 0.0f) {
      foeVy_ -= kGravity * dt;
      foeY_ += foeVy_ * dt;
      if (foeY_ <= 0.0f) {
        if (foeVy_ < -40.0f) {
          foeVy_ = -foeVy_ * 0.42f;   // a cartoon bounce
          foeSquash_ = 1.3f;
          queued_ = Sfx::Boing;
        } else {
          foeY_ = 0.0f;
          foeVy_ = 0.0f;
        }
      }
    }
    if (foeStun_ <= 0.0f) {
      foeMood_ = foeDizzy_ > 0.0f ? Foe::Dizzy : Foe::Upset;
    }
    return;
  }

  if (foeDizzy_ > 0.0f) foeDizzy_ -= dt;
  if (foeTaunt_ > 0.0f && foeBolt_ <= 0.0f) {
    foeVx_ = 0.0f;
    foeTaunt_ -= dt;
    foeMood_ = Foe::Laugh;
    foeSquash_ += (1.0f - foeSquash_) * (dt * 6.0f);
    return;
  }

  foeSquash_ += (1.0f - foeSquash_) * (dt * 6.0f);

  // He walks rather than teleporting. The first version moved him a fixed 26 px
  // per decision, which made the whole match a coin flip between "cornered and
  // pummelled" and "never in range".
  foeX_ += foeVx_ * dt;
  if (foeX_ < kArenaLeft) { foeX_ = kArenaLeft; foeVx_ = 0.0f; }
  if (foeX_ > kArenaRight) { foeX_ = kArenaRight; foeVx_ = 0.0f; }
  // He cannot walk through her either, but he can leap over her: that is the one
  // way out of a corner, and it is funnier than being trapped. A bolt is the
  // exception - he is crossing over the top of her, and the clamp below caught him
  // at hip height and stopped the whole chase dead.
  if (foeY_ < 26.0f && foeBolt_ <= 0.0f) {
    const float minGap = 16.0f;
    // Only when there is arena behind her to be blocked into. A push that lands
    // outside the wall is a one-frame teleport into it, and with her standing in
    // the left corner that was nine pixels of Calvin drawn inside the scenery.
    // She re-clamps after her half of this; he did not.
    const float behind = sisX_ - minGap;
    const float inFront = sisX_ + minGap;
    if (behind >= kArenaLeft && foeX_ > behind && foeX_ < sisX_ && foeVx_ < 0.0f) {
      foeX_ = behind;
      foeVx_ = 0.0f;
    } else if (inFront <= kArenaRight && foeX_ < inFront && foeX_ > sisX_ && foeVx_ > 0.0f) {
      foeX_ = inFront;
      foeVx_ = 0.0f;
    }
  }

  // Gravity, always, so a jump comes back down even if the AI changes its mind.
  if (foeY_ > 0.0f || foeVy_ > 0.0f) {
    foeVy_ -= kGravity * dt;
    foeY_ += foeVy_ * dt;
    if (foeY_ <= 0.0f) {
      foeY_ = 0.0f;
      foeVy_ = 0.0f;
    }
  }

  if (foeLeapCool_ > 0.0f) foeLeapCool_ -= dt;
  if (foeSwipe_ > 0.0f) foeSwipe_ -= dt;

  // Standing on top of her is the one way he gets inside the gap she is owed,
  // and she used to be teleported out of it. Both give ground now, a walking
  // step each, so an overlap closes in about a tenth of a second instead of
  // lasting until she stops pushing. This has to be here rather than on landing:
  // in a corner the clamp above is skipped for want of room behind her, and he
  // can then stand on her for as long as he likes.
  if (foeY_ < 26.0f) {
    const float gap = foeX_ - sisX_;
    const float minGap = 18.0f;
    if (fabsf(gap) < minGap) {
      const float push = minGap - fabsf(gap);
      const float step = kSisWalkSpeed * dt;
      const float give = push < step ? push : step;
      const float room = gap >= 0.0f ? kArenaRight - foeX_ : foeX_ - kArenaLeft;
      if (room > 0.0f) foeX_ += gap >= 0.0f ? (room < give ? room : give) : -(room < give ? room : give);
    }
  }

  // Bolting is not a decision, it is an emergency. He runs flat out away from
  // her; when away is a wall he goes over her head instead, which is the only
  // way out of a 96 px arena. A punch that lands after the grace window ends it.
  if (foeBolt_ > 0.0f) {
    foeBolt_ -= dt;
    foeMood_ = Foe::Shocked;

    // A swipe as he goes past: he is not a threat, he is a nuisance. Not while
    // he is still springing clear - he has not gone past anything yet, he is
    // standing where she just punched him, so the swipe always landed and it
    // charged her for the hit that started the run.
    const bool springingClear = foeBolt_ > kBoltSeconds - kBoltGrace;
    if (!springingClear && foeSwipe_ <= 0.0f && fabsf(foeX_ - sisX_) < 24.0f &&
        sisHealth_ > 0) {
      takeSisHit(kFoeSwipeDamage, sisX_ + 4.0f, 88.0f);
      // The swipe is a punch too: the arm is out, so the hit that costs her five
      // is the same hit the player sees.
      foeSwing_ = kFoeSwing;
      foeSwipe_ = 0.9f;
    }

    // Running away is when a little brother is at his most annoying: he turns
    // and lobs a toy car over his shoulder as he goes. He does not stop for it -
    // the bolt is the chase, and a throw that called the chase off would be a
    // time-out. This is also where most of his cars come from: she is only ever
    // out of his reach when he is leaving it.
    if (foeCarCool_ <= 0.0f && foeCarWindup_ <= 0.0f && carT_ < 0.0f && foeY_ <= 0.0f &&
        sisHealth_ > 0 && fabsf(foeX_ - sisX_) > kCarMinGap) {
      foeCarWindup_ = kCarWindup;
      carToX_ = sisX_;
      queued_ = Sfx::Taunt;
    }

    // While he is in the air the arc *is* the movement. Steering him mid-jump
    // was what made every bolt a bounce in place against a wall.
    if (foeY_ <= 0.0f) {
      const float away = foeX_ >= sisX_ ? 1.0f : -1.0f;
      const bool roomAway = (away > 0.0f && foeX_ < kArenaRight - 8.0f) ||
                            (away < 0.0f && foeX_ > kArenaLeft + 8.0f);
      const bool tooClose = fabsf(foeX_ - sisX_) < 22.0f;
      if (roomAway && !tooClose) {
        foeVx_ = away * kFoeBoltSpeed;
      } else if (foeLeapCool_ <= 0.0f) {
        // 190 up reaches 43 px, clear of the 30 px a punch can reach.
        foeVy_ = 230.0f;
        foeVx_ = -away * 118.0f;
        foeLeapCool_ = 0.9f;
        queued_ = Sfx::Boing;
      } else {
        // Cornered with the hop still on cooldown. This is the window the whole
        // chase exists to earn.
        foeVx_ = 0.0f;
      }
    }
    if (foeBolt_ <= 0.0f) {
      // Out of puff even if she never caught him: he stands and heaves, which is
      // the window a player who gave up the chase still gets.
      foeTired_ = kFoeTiredSeconds;
      foeMood_ = Foe::Upset;
    }
    return;
  }

  // Out of puff, and a sitting duck for the same reason being tired is funny.
  if (foeTired_ > 0.0f) {
    foeTired_ -= dt;
    foeVx_ = 0.0f;
    foeMood_ = Foe::Upset;
    return;
  }

  // The car, raised. He plants his feet and holds it up, and the whole arc is on
  // the floor from this moment - including the spot it will land on, which is
  // wherever she happened to be standing. Nothing is hidden, so a player who
  // takes one step is safe and a player who stands still is not.
  if (foeCarWindup_ > 0.0f) {
    foeVx_ = 0.0f;
    foeMood_ = Foe::Smirk;
    return;
  }

  // Out of her reach his fists are useless, so that is where the toy car comes
  // out: the one thing a little brother has that a big sister has not. The
  // cooldown is the only thing that rations it, so the throw is a habit of his
  // rather than a dice roll - a test can say when it will happen.
  if (foeCarCool_ <= 0.0f && carT_ < 0.0f && foeY_ <= 0.0f && sisHealth_ > 0 &&
      fabsf(foeX_ - sisX_) > kCarMinGap) {
    foeCarWindup_ = kCarWindup;
    carToX_ = sisX_;
    foeVx_ = 0.0f;
    foeMood_ = Foe::Smirk;
    queued_ = Sfx::Taunt;
    return;
  }


  // His swing, in two halves. He plants his feet and winds up for a third of a
  // second first, which is the whole point: an attack the player cannot see
  // coming is a tax, and one that is telegraphed is a thing to step out of.
  //
  // Checked every frame rather than on a decision. Inside the decision table it
  // had to coincide with a decision *and* a finished cooldown *and* her being in
  // range, and it managed 1.2 swings a round - half his rounds he never swung at
  // all, which is exactly what "he is not fighting back" looked like.
  if (foeWindup_ > 0.0f) {
    foeWindup_ -= dt;
    foeVx_ = 0.0f;
    foeMood_ = Foe::Smirk;
    if (foeWindup_ <= 0.0f) {
      ++swings_;
      // The blow and the picture are the same instant: the arm is at full
      // stretch from here, hit or miss, for kFoeSwing.
      foeSwing_ = kFoeSwing;
      const float reach = foeX_ - sisX_;
      if (fabsf(reach) < kFoeReach && range01() < 0.6f) {
        takeSisHit(kFoeHitDamage, sisX_ + 6.0f, 92.0f);
        // ...and then he gets out of range. Standing still after landing one is
        // what made him lose every exchange: she answered on the same beat.
        foeVx_ = (foeX_ >= sisX_ ? 1.0f : -1.0f) * kFoeWalkSpeed * 1.8f;
        foeDecision_ = kFoeBackOff;
      } else {
        foeMood_ = Foe::Laugh;   // swung at the air, and thinks that is funny
      }
      foeAttackCool_ =
          kFoeAttackCoolFast + range01() * (kFoeAttackCoolSlow - kFoeAttackCoolFast);
    }
    return;
  }

  // Smarter in one specific way, and the only way that fits a 6-year-old: he
  // waits for her to be recovering from her own punch. She cannot answer while
  // `punchCooldown_` is running, so that is when he commits. After kFoePatience
  // seconds of not getting that opening he takes the swing anyway, which is what
  // keeps a player who never punches from being unattackable.
  const bool sheIsRecovering = punchCooldown_ > 0.0f;
  const bool impatient = foeAttackCool_ < -kFoePatience;
  if (foeAttackCool_ <= 0.0f && (sheIsRecovering || impatient) && foeY_ <= 0.0f &&
      fabsf(foeX_ - sisX_) < kFoeReach) {
    foeWindup_ = kFoeWindup;
    foeVx_ = 0.0f;
    snprintf(words_[nextWord_].text, sizeof words_[nextWord_].text, "%s", "HM!");
    words_[nextWord_].x = foeX_;
    words_[nextWord_].y = 74.0f;
    words_[nextWord_].age = 0.0f;
    words_[nextWord_].life = 0.4f;
    nextWord_ = static_cast<uint8_t>((nextWord_ + 1) % kMaxComicWords);
    queued_ = Sfx::Taunt;
    return;
  }

  foeDecision_ -= dt;
  if (foeDecision_ > 0.0f) return;

  // Calvin's whole personality, in six cases. He is not trying to win; he is
  // trying to be annoying, which is why he taunts more often than he attacks.
  const float gap = foeX_ - sisX_;
  const float roll = range01();
  foeDecision_ = 0.4f + range01() * 0.5f;
  foeMood_ = foeDizzy_ > 0.0f ? Foe::Dizzy : Foe::Smirk;

  // Cornered with no room to back off: leap over her. Without this the player
  // can trap him against a wall and punch until the round ends, which is what
  // made the first tuning pass either 10 seconds or 40 and nothing in between.
  const bool cornered = (foeX_ > kArenaRight - 12.0f && gap < 28.0f) ||
                        (foeX_ < kArenaLeft + 12.0f && gap > -28.0f);
  if (cornered && foeY_ <= 0.0f && roll < 0.7f) {
    foeVy_ = 150.0f;
    foeVx_ = gap < 0.0f ? 70.0f : -70.0f;
    if (fabsf(gap) < 6.0f) foeVx_ = 80.0f;
    foeTaunt_ = 0.0f;
    queued_ = Sfx::Boing;
    return;
  }

  // He gloats from a safe distance, not from inside her guard.
  if (roll < 0.18f && fabsf(gap) > 26.0f) {
    foeTaunt_ = 0.6f;
    queued_ = Sfx::Taunt;
    return;
  }
  if (roll < 0.30f && foeY_ == 0.0f) {
    foeVy_ = 110.0f;   // a little hop - away from her, not on the spot
    foeVx_ = gap >= 0.0f ? 46.0f : -46.0f;
    queued_ = Sfx::Boing;
    return;
  }
  // Otherwise he keeps his distance: away when she is close, back in when he is
  // bored, which is what a little brother does. This is the only thing standing
  // between the player and a ten-second knockout, so it is deliberately the
  // biggest number in his behaviour.
  //
  // `gap` is signed, so "away" depends on which side of her he is on. The first
  // version of this was a flat -1 when she was close, which walked him *into*
  // her every time he happened to be on her right: measured, he was within
  // punching distance 74% of the round, which is what "he just stands there"
  // looked like on the panel.
  const float away = gap >= 0.0f ? 1.0f : -1.0f;
  const float dir = fabsf(gap) < 34.0f
                        ? away
                        : (fabsf(gap) > 70.0f ? -away : (roll < 0.5f ? away : -away));
  // A slow shuffle, not a sprint: he has to be walk-downable or there is nothing
  // to chase. The speed he gets is the bolt, and he only gets it after a few hits.
  foeVx_ = dir * kFoeWalkSpeed;
  if (foeX_ < kArenaLeft) foeX_ = kArenaLeft;
  if (foeX_ > kArenaRight) foeX_ = kArenaRight;
}

// ---------------------------------------------------------------------------
// the bonus stage: two children and a vending machine
// ---------------------------------------------------------------------------

void Fight::startBonus() {
  phase_ = FightPhase::Bonus;
  phaseTime_ = 0.0f;
  bonusLeft_ = kBonusSeconds;
  machineHealth_ = kMachineHealth;
  machineBroke_ = false;
  candy_ = 0;
  machineShake_ = 0.0f;
  sisBonusPunch_ = 0.0f;
  foeBonusPunch_ = kFoeBonusPunch;
  sweetFlash_ = 0.0f;
  punchCooldown_ = 0.0f;
  mark_ = 0.5f;
  markDir_ = 1.0f;
  sweep_ = kBonusSweepFast + range01() * (kBonusSweepSlow - kBonusSweepFast);
  lastDown_ = false;
  bonusHits_ = 0;
  bonusMisses_ = 0;
  // Either side of the machine, both facing it. The machine is 34 wide, so its
  // edges are 47 and 81; they stand a body's width clear of those.
  sisX_ = 47.0f - 14.0f;
  foeX_ = 81.0f + 14.0f;
  sisY_ = 0.0f;
  foeY_ = 0.0f;
  sisMood_ = Sis::Focused;
  foeMood_ = Foe::Laugh;
  for (uint8_t i = 0; i < kMaxComicWords; ++i) words_[i] = ComicWord{};
  snprintf(words_[0].text, sizeof words_[0].text, "%s", "SMASH!");
  words_[0].x = 64.0f;
  words_[0].y = 40.0f;
  words_[0].age = 0.0f;
  words_[0].life = 0.9f;
  nextWord_ = 1;
  queued_ = Sfx::Play;
}

void Fight::tickBonus(const Input& in, float dt) {
  bonusLeft_ -= dt;
  if (sisBonusPunch_ > 0.0f) sisBonusPunch_ -= dt;
  if (foeBonusPunch_ > 0.0f) foeBonusPunch_ -= dt;
  if (machineShake_ > 0.0f) machineShake_ -= dt;
  if (sweetFlash_ > 0.0f) sweetFlash_ -= dt;
  if (punchCooldown_ > 0.0f) punchCooldown_ -= dt;

  const bool live = bonusLeft_ > 0.0f && !machineBroke_;

  // Where the marker was when the player pressed: the frame on screen, not the
  // one this tick moves it to. Judging the press against the advanced position
  // would shrink the green by a frame on the way in and stretch it on the way
  // out, which reads as the game eating perfectly good presses.
  const float seen = mark_;

  // The marker. It bounces off both ends, like Beat Drop's, because a marker
  // that wrapped would be impossible to read at the join.
  mark_ += markDir_ * sweep_ * dt;
  if (mark_ > 1.0f) { mark_ = 2.0f - mark_; markDir_ = -1.0f; }
  if (mark_ < 0.0f) { mark_ = -mark_; markDir_ = 1.0f; }

  // Her punches are the only ones that count, and now only the timed ones do.
  // Only a fresh press counts, never a held button: holding it is a way to skip
  // the game, which is the same reason Beat Drop consumes its edge.
  const bool down = in.pressed || in.button;
  const bool edge = down && !lastDown_;
  lastDown_ = down;
  if (live && edge) {
    sisBonusPunch_ = 0.14f;
    queued_ = Sfx::Punch;
    const bool green = fabsf(seen - 0.5f) < kBonusGreen;
    if (green) {
      const uint8_t before = sweetsFor(bonusHits_);
      ++bonusHits_;
      machineShake_ = 0.18f;
      // A sweet is one timed hit too far for the row at the top: it pops, with
      // the coin noise, so the reward lands on the frame it is earned.
      if (sweetsFor(bonusHits_) > before) {
        sweetFlash_ = 0.45f;
        queued_ = Sfx::Coin;
      }
    } else {
      // A punch that lands on the cabinet instead of the sweet spot: no sweet,
      // and the word says why, because "nothing happened" reads as a bug. It
      // still dents the steel - which is what makes mashing end in a wreck.
      ++bonusMisses_;
      machineShake_ = machineShake_ > 0.06f ? machineShake_ : 0.06f;
      if (nextWord_ < kMaxComicWords) {
        ComicWord& w = words_[nextWord_++];
        snprintf(w.text, sizeof w.text, "%s", "miss!");
        w.x = sisX_ + 10.0f;
        w.y = 78.0f;
        w.age = 0.0f;
        w.life = 0.5f;
      }
    }
    // Timed or not, the cabinet takes the punch.
    machineHealth_ =
        machineHealth_ > kMachineHitDamage ? machineHealth_ - kMachineHitDamage : 0;
    if (machineHealth_ == 0) {
      machineBroke_ = true;
      machineShake_ = 0.6f;
      queued_ = Sfx::Bonk;
      // The tenth second comes now rather than whenever the clock would have
      // run out: the cabinet has gone, and the explosion is the finish scene.
      // (Before, a wreck mid-stage left the player watching a dead machine for
      // the rest of the ten seconds.)
      bonusLeft_ = 0.0f;
    }
  }

  // His own rhythm, purely for the look of it. He gets a comic word because a
  // child hitting a machine that ignores him is the funniest thing on the panel.
  if (live && foeBonusPunch_ <= 0.0f) {
    foeBonusPunch_ = kFoeBonusPunch;
    machineShake_ = machineShake_ > 0.10f ? machineShake_ : 0.10f;
    if (nextWord_ < kMaxComicWords) {
      ComicWord& w = words_[nextWord_++];
      snprintf(w.text, sizeof w.text, "%s", "hnngh!");
      w.x = foeX_ - 6.0f;
      w.y = 86.0f;
      w.age = 0.0f;
      w.life = 0.6f;
    }
  }

  // Sweets, decided once the ten seconds are up, from the timed hits alone: the
  // marker crosses the cabinet about ten times in ten seconds, so 3/6/9 is a
  // sloppy, a steady and a sharp player. A wreck pays nothing whatever was landed
  // on it.
  if (bonusLeft_ <= 0.0f) {
    candy_ = machineBroke_ ? 0 : sweetsFor(bonusHits_);
  }
}

uint8_t Fight::candySoFar() const { return sweetsFor(bonusHits_); }

void Fight::update(const Input& in, float dt) {
  if (dt > 0.1f) dt = 0.1f;
  anim_ += dt;
  phaseTime_ += dt;
  tickEffects(dt);

  if (phase_ == FightPhase::Title) {
    if (in.pressed) {
      startRound();
      queued_ = Sfx::Play;
    }
    return;
  }

  if (phase_ == FightPhase::Won) {
    // The victory scene runs on its own, and a press takes the winners to the
    // vending machine. The payout lives in the app, which is where the session
    // and the wallet are.
    foeAnim_ += dt;
    if (in.pressed) startBonus();
    return;
  }

  if (phase_ == FightPhase::Lost) {
    // Nothing to press here: the app sees the phase and pays out a loss.
    foeAnim_ += dt;
    return;
  }

  if (phase_ == FightPhase::Bonus) {
    tickBonus(in, dt);
    return;
  }

  // --- the fight ---
  roundLeft_ -= dt;
  if (roundLeft_ <= 0.0f) {
    roundLeft_ = 0.0f;
    // A timeout is not a knockout: she won because she was standing with more
    // health, not because she flattened him. The HUD says which.
    endedOnClock_ = true;
    phase_ = sisHealth_ >= foeHealth_ ? FightPhase::Won : FightPhase::Lost;
    queued_ = sisHealth_ >= foeHealth_ ? Sfx::Win : Sfx::Lose;
    return;
  }

  if (punchCooldown_ > 0.0f) punchCooldown_ -= dt;
  if (sisPunchTime_ > 0.0f) {
    sisPunchTime_ -= dt;
    // Not over the top of the hit she is still wincing about: that one restores
    // the mood itself when it ends.
    if (sisPunchTime_ <= 0.0f && sisHurtFace_ <= 0.0f) sisMood_ = rageMood();
  }

  // Walk. No jump and no duck: up and down on this stick did nothing the player
  // wanted - a fight you cannot leave the floor in reads as a bug, not as a
  // move - so the stick is left and right and nothing else.
  const float dir = in.x > 25 ? 1.0f : (in.x < -25 ? -1.0f : 0.0f);
  sisDucking_ = false;
  {
    sisX_ += dir * kSisWalkSpeed * dt;
    if (sisX_ < kArenaLeft) sisX_ = kArenaLeft;
    if (sisX_ > kArenaRight) sisX_ = kArenaRight;
    // They block each other. Walking straight through him was not just a visual
    // bug: it put her behind him, where the punch test says she is not in range,
    // so a player holding right could end up punching the air at point-blank.
    //
    // Only from the side she is on. Without that test the clamp fired whenever
    // she was to his right and holding right - which is every time he leaps over
    // her - and snapped her left to `foeX_ - 18`: measured, 1760 single-frame
    // jumps in 11049 frames, the worst 81 px of teleport in one thirtieth of a
    // second. That is the "she ends up somewhere else without walking" bug.
    const float minGap = 18.0f;
    if (foeY_ < 26.0f) {
      float keep = sisX_;
      if (dir > 0.0f && sisX_ < foeX_ && sisX_ > foeX_ - minGap) keep = foeX_ - minGap;
      if (dir < 0.0f && sisX_ > foeX_ && sisX_ < foeX_ + minGap) keep = foeX_ + minGap;
      // And she is pushed at most one walking step a frame. A leap can land him
      // deep inside the 18 px she is owed, and separating that in one frame was
      // still a teleport - just a rarer one: 117 in 14746 frames, the worst 15 px
      // in a thirtieth of a second. Now it is a slide out of an overlap over two
      // or three frames, which reads as him barging into her.
      const float step = kSisWalkSpeed * dt;
      if (keep < sisX_ - step) keep = sisX_ - step;
      if (keep > sisX_ + step) keep = sisX_ + step;
      sisX_ = keep;
      if (sisX_ < kArenaLeft) sisX_ = kArenaLeft;
      if (sisX_ > kArenaRight) sisX_ = kArenaRight;
    }
  }
  // punch: a tap always throws one, a held button keeps throwing them, and a full
  // meter turns the next one into the BIG SISTER SMACK. That means the special
  // needs no second button, which the toy does not have.
  const bool wantPunch = in.pressed || in.button;
  if (wantPunch && punchCooldown_ <= 0.0f) {
    punch(meter_ >= 100);
  }

  tickFoe(dt);

  if (foeHealth_ == 0) {
    phase_ = FightPhase::Won;
    phaseTime_ = 0.0f;
    foeMood_ = Foe::Upset;
    queued_ = Sfx::Win;
    return;
  }
  if (sisHealth_ == 0) {
    phase_ = FightPhase::Lost;
    phaseTime_ = 0.0f;
    sisMood_ = Sis::Annoyed;
    queued_ = Sfx::Lose;
  }
}

// The arc, in one expression, so the picture and the hit test cannot disagree:
// a straight line across and a parabola up, with the two ends at the height of
// his hand and of the floor.
float Fight::carX() const {
  if (carT_ < 0.0f) return carFromX_;
  const float u = carT_ / kCarFlight > 1.0f ? 1.0f : carT_ / kCarFlight;
  return carFromX_ + (carToX_ - carFromX_) * u;
}

float Fight::carHeight() const {
  if (carT_ < 0.0f) return 0.0f;
  const float u = carT_ / kCarFlight > 1.0f ? 1.0f : carT_ / kCarFlight;
  return kCarHandH * (1.0f - u) + kCarApex * 4.0f * u * (1.0f - u);
}

Sfx Fight::takeSfx() {
  const Sfx s = queued_;
  queued_ = Sfx::Count;
  return s;
}

const char* Fight::hint() const {
  switch (phase_) {
    case FightPhase::Title:
      return "press to fight";
    case FightPhase::Fight:
      return phaseTime_ < 2.5f ? "stick move, press punch" : "";
    case FightPhase::Won:
      // 15 chars = 118 px. "press: candy time" is 17 and was clipped by 7 px:
      // the hint has 128 px and this is the panel that will not overflow.
      return "press for candy";
    case FightPhase::Lost:
      return "next time!";
    case FightPhase::Bonus:
      // Once the tenth second is up the finish scene is playing and there is
      // nothing to press: the payout screen follows on its own.
      if (bonusLeft_ <= 0.0f) return "";
      return phaseTime_ < 4.0f ? "press on green" : "";
  }
  return "";
}

bool Fight::demoInput(Input& out) const {
  if (phase_ == FightPhase::Title) {
    out.pressed = true;
    return true;
  }
  if (phase_ != FightPhase::Fight) return false;
  const float gap = foeX_ - sisX_;
  out = Input{};
  // A competent player steps off the ring. The car lands where she was standing
  // when he raised it, so the answer is a step sideways and the same step answers
  // the whole 1.7 s: he cannot take it back once the car is up.
  if (carT_ >= 0.0f || foeCarWindup_ > 0.0f) {
    const float off = sisX_ - carToX_;
    if (fabsf(off) < kCarReach + 8.0f) {
      float want = off >= 0.0f ? 1.0f : -1.0f;
      // away from the ring, but a wall is a wall
      if (want > 0.0f && sisX_ > kArenaRight - 6.0f) want = -1.0f;
      if (want < 0.0f && sisX_ < kArenaLeft + 6.0f) want = 1.0f;
      out.x = static_cast<int8_t>(want * 80.0f);
      return true;
    }
  }
  // He leaps over her when cornered, so a competent player has to turn round.
  // The first version of this only ever walked right, which left it punching air
  // behind its own back - and made the tuning report a round that was either 10
  // seconds or 40 with nothing in between.
  if (gap > kPunchReach - 4.0f) {
    out.x = 80;
    return true;
  }
  if (gap < -(kPunchReach - 4.0f)) {
    out.x = -80;
    return true;
  }
  // in range: punch on a rhythm, like a person would
  const float beat = fmodf(anim_ * 4.0f, 1.0f);
  out.pressed = beat < 0.12f;
  out.button = false;
  return true;
}

// ---------------------------------------------------------------------------
// panel A: the fight
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// panel A, the bonus stage
// ---------------------------------------------------------------------------

void Fight::drawBonus(gfx::Canvas& c) const {
  const int16_t shake =
      machineShake_ > 0.0f ? static_cast<int16_t>(sinf(anim_ * 70.0f) * 2.0f) : 0;
  c.fill(kBg);

  // The same alley as the fight: the machine is a thing in that world, not a
  // separate screen with its own rules.
  c.rect(0, 18, gfx::kPanelWidth, 34, kSky);
  c.rect(0, 52, gfx::kPanelWidth, 26, kSkyLow);
  c.rect(0, 78, gfx::kPanelWidth, 62, gfx::rgb565(70, 46, 88));
  c.rect(0, kGroundY, gfx::kPanelWidth, 2, kDim);
  c.rect(0, kGroundY + 2, gfx::kPanelWidth,
         static_cast<int16_t>(gfx::kPanelHeight - kGroundY - 2), kFloor);

  // The machine: a tall cabinet with a glass front, spiral shelves, a coin slot
  // and a flap. Its own shape - a subway machine, not any particular one.
  const int16_t mx = static_cast<int16_t>(64 - kMachineW / 2 + shake);
  const int16_t my = static_cast<int16_t>(kGroundY - kMachineH);
  const uint16_t body = machineBroke_ ? gfx::rgb565(120, 70, 70) : kPoster;
  c.rect(mx, my, kMachineW, kMachineH, body);
  c.frameRect(mx, my, kMachineW, kMachineH, kInk);   // outline, so it reads on the floor
  // Headband with the brand lozenge: a white plate, no lettering, because a word
  // at this size is a smudge and a copied logo is somebody else's.
  c.rect(mx + 1, my + 1, kMachineW - 2, 8, kInk);
  c.rect(mx + 4, my + 4, 20, 3, machineBroke_ ? kWarn : kPoster2);
  c.rect(mx + 26, my + 3, 5, 5, kAccent);   // coin light

  // Glass front. It was drawn dark - the obvious choice, since a real machine has
  // dark glass and bright sweets behind it - and it made a third of the machine
  // invisible: measured, 37% of its box was below luma 60 on a panel where
  // anything under about 100 is a smudge. The glass is pale blue now and the
  // sweets are the brightest things on it, which is the same information the
  // other way round.
  const int16_t gx = mx + 3;
  const int16_t gy = my + 12;
  const int16_t gw = 20;
  const int16_t gh = 46;
  const uint16_t kGlass = gfx::rgb565(96, 176, 240);
  c.rect(gx, gy, gw, gh, kGlass);
  c.frameRect(gx, gy, gw, gh, kInk);

  // Four shelves of sweets, each a coloured blob. The rows thin out as the
  // machine is emptied, which is the only progress the player can see while
  // playing rather than reading a bar.
  const uint16_t taken =
        static_cast<uint16_t>(kMachineHealth - machineHealth_) * 4u / kMachineHealth;
  for (uint8_t row = 0; row < 4; ++row) {
    const int16_t sy = static_cast<int16_t>(gy + 5 + row * 11);
    const bool shelfGone = row < taken;
    if (shelfGone) continue;
    c.rect(gx + 1, static_cast<int16_t>(sy + 4), gw - 2, 1, kInk);
    for (uint8_t i = 0; i < 5; ++i) {
      const uint16_t col = kSweetColours[(row + i) % 3];
      c.circle(static_cast<int16_t>(gx + 3 + i * 4), sy, 1, col);
      c.circle(static_cast<int16_t>(gx + 3 + i * 4), sy, 2, col);
      c.circle(static_cast<int16_t>(gx + 3 + i * 4), sy, 1, kInk);
    }
  }

  // Coin slot, keypad, flap.
  c.rect(mx + 26, my + 16, 5, 12, kBg);
  c.rect(mx + 27, my + 18, 3, 6, kAccent);
  c.rect(mx + 25, my + 16, 7, 1, kInk);   // the lip, so the slot is not just a hole
  for (uint8_t i = 0; i < 3; ++i) {
    c.rect(static_cast<int16_t>(mx + 25 + (i % 2) * 4), static_cast<int16_t>(my + 34 + i * 4),
           3, 2, kDim);
  }
  c.rect(mx + 4, my + 64, 26, 18, machineBroke_ ? kWarn : kInk);   // the flap
  c.rect(mx + 6, my + 66, 22, 4, machineBroke_ ? kBg : kAccent);   // the handle
  c.rect(mx + 6, my + 76, 22, 3, kBg);                             // the mouth, and only
                                                                   // this is dark

  // A wrecked cabinet: the glass is out of the frame - a dark hole with the
  // last shards still stuck in it - and a crack chevrons down the front. It
  // stops pretending to be a machine.
  if (machineBroke_) {
    c.rect(gx, gy, gw, gh, kBg);
    c.frameRect(gx, gy, gw, gh, kWarn);
    c.triangle(gx + 1, gy + 1, gx + 8, gy + 1, gx + 1, gy + 10, kPoster2);
    c.triangle(gx + gw - 1, gy + gh - 1, gx + gw - 8, gy + gh - 1, gx + gw - 1, gy + gh - 10,
               kPoster2);
    c.line(mx + 4, my + 10, mx + 14, my + 24, kInk);
    c.line(mx + 14, my + 24, mx + 6, my + 38, kInk);
    c.line(mx + 6, my + 38, mx + 15, my + 54, kInk);
    c.line(mx + 15, my + 54, mx + 9, my + 70, kInk);
    // the flap hangs open
    c.rect(mx + 4, my + 78, 26, 4, kWarn);
  }

  // Hers on the left, his on the right, both facing the machine.
  AuroraPose sis;
  sis.cx = static_cast<int16_t>(sisX_);
  sis.feetY = kGroundY;
  sis.scale = kFighterScale;
  sis.mood = Sis::Focused;
  sis.anim = anim_;
  sis.punchReach = sisBonusPunch_ > 0.0f ? 12 : 0;
  sis.facing = 1;
  sis.lean = sisBonusPunch_ > 0.0f ? 2 : 0;
  drawAurora(c, sis);

  CalvinPose foe;
  foe.cx = static_cast<int16_t>(foeX_);
  foe.feetY = kGroundY;
  foe.scale = kFighterScale;
  foe.mood = machineBroke_ ? Foe::Upset : Foe::Smirk;
  foe.anim = anim_;
  foe.facing = -1;
  foe.lean = foeBonusPunch_ > 0.0f ? 2 : 0;
  foe.squash = foeBonusPunch_ > 0.0f ? 1.15f : 1.0f;
  drawCalvin(c, foe);

  if (bonusLeft_ <= 0.0f) {
    // The finish scene has the panel to itself: no clock, no track, no health
    // bar - the game is over and this is what came out of it.
    drawBonusFinish(c, -bonusLeft_);
  } else {
    // The machine's health, at the top, because it is the only thing being hit.
    bar(c, 20, 3, 88, 6, machineHealth_ / static_cast<float>(kMachineHealth),
        machineHealth_ > 20 ? kGood : kWarn);

    // Seconds left, in the same well as the fight's clock so the two stages read
    // the same way.
    char clock[8];
    const unsigned secs = static_cast<unsigned>(bonusLeft_ + 0.99f);
    snprintf(clock, sizeof clock, "%02u", secs);
    gfx::drawTextOutlined(c, clock, static_cast<int16_t>(64 - gfx::textWidth(clock, 2) / 2), 12,
                          secs <= 3u ? kWarn : kInk, kBg, 2);

    // The sweets in hand, in a row at the top right: one wrapped candy for each
    // sweet the timed hits so far would pay (sweetsFor, the same table the
    // payout uses, so the row cannot lie). The newest one pops for a moment when
    // it is earned.
    const uint8_t onCourse = candySoFar();
    for (uint8_t i = 0; i < onCourse; ++i) {
      const bool newest = i + 1 == onCourse && sweetFlash_ > 0.0f;
      const float s = newest ? 1.0f + sweetFlash_ * 1.1f : 1.0f;
      gfx::hud::sweet(c, static_cast<int16_t>(119 - i * 13), 18, kSweetColours[i % 3], s);
    }

    // The timing track: the same shape as Beat Drop's, because it is the same
    // idea and a player who has played that one should not have to learn it
    // twice. The green is drawn exactly where it scores - kBonusGreen either
    // side of the middle - rather than as a decoration that pays out for
    // missing it.
    const int16_t tx = 20;
    const int16_t tw = 88;
    const int16_t ty = 32;
    const int16_t th = 8;
    c.rect(tx, ty, tw, th, gfx::rgb565(80, 74, 104));
    const int16_t gw = static_cast<int16_t>(kBonusGreen * 2.0f * tw);
    c.rect(static_cast<int16_t>(tx + tw / 2 - gw / 2), ty, gw, th, kGood);
    // The needle: white with a dark edge either side. White alone is 41 luma
    // above the green it is meant to be pointing at, and amber - the obvious
    // arcade colour - is exactly the same luma as that green, so the marker
    // vanished into the band that was scoring. The edges make it read on the
    // purple well and on the green alike, and it sticks 5 px out of the track
    // above and below so it is findable without reading the colours at all.
    const int16_t mxm = static_cast<int16_t>(tx + mark_ * tw);
    c.rect(static_cast<int16_t>(mxm - 3), static_cast<int16_t>(ty - 5), 6, th + 10, kBg);
    c.rect(static_cast<int16_t>(mxm - 1), static_cast<int16_t>(ty - 5), 3, th + 10, kInk);
  }

  // Comic words, outlined so they read over anything.
  for (uint8_t i = 0; i < kMaxComicWords; ++i) {
    const ComicWord& w = words_[i];
    if (w.life <= 0.0f || w.text[0] == '\0') continue;
    int16_t x = static_cast<int16_t>(w.x - gfx::textWidth(w.text, 1) / 2.0f);
    // Pinned on the panel. An outlined word is drawn eight times, one pixel each
    // way, so a word at x = 0 pokes off the edge six times and the text guard
    // counts every one of them.
    x = keepOnPanel(x, w.text, 1);
  }
}

// The finish scene: the kBonusHold seconds after the tenth second, when the
// player finds out what the machine gave them. `t` counts up from 0 and is just
// -bonusLeft_, so it cannot get out of step with the stage. Two stories: the
// sweets come out of the flap; or the cabinet came apart and nobody gets any.
void Fight::drawBonusFinish(gfx::Canvas& c, float t) const {
  const int16_t bx = 64;
  const int16_t by = static_cast<int16_t>(kGroundY - kMachineH / 2);

  if (machineBroke_) {
    // --- the wreck ---------------------------------------------------------
    // One white impact frame, then a fireball blooms out of the cabinet, goes
    // from white through amber and red, and shrinks away; a ring of dots
    // shockwaves out across the floor; bits of cabinet fly on arcs and land;
    // smoke climbs off the wreck.
    if (t < 0.07f) {
      c.fill(gfx::rgb565(255, 250, 232));
      return;
    }
    const float bloom = t < 0.40f ? t / 0.40f : 1.0f;
    const float fade = t < 0.40f ? 1.0f : (t < 1.05f ? 1.0f - (t - 0.40f) / 0.65f : 0.0f);
    if (fade > 0.0f) {
      const float rOut = (30.0f + 30.0f * bloom) * (0.30f + 0.70f * fade);
      const uint16_t outer = t < 0.55f ? kWarn : gfx::rgb565(255, 120, 96);
      // The spikes first, so the ball sits on them: twelve of them, alternate
      // long and short, turning as the ball dies.
      for (uint8_t i = 0; i < 12; ++i) {
        const float a = static_cast<float>(i) * 0.5235988f + t * 1.6f;
        const float reach = rOut * (i & 1 ? 1.0f : 1.55f) + 8.0f;
        c.line(bx, by, static_cast<int16_t>(bx + cosf(a) * reach),
               static_cast<int16_t>(by + sinf(a) * reach), outer);
      }
      c.circle(bx, by, static_cast<int16_t>(rOut), outer);
      c.circle(bx, by, static_cast<int16_t>(rOut * 0.64f), kAccent);
      c.circle(bx, by, static_cast<int16_t>(rOut * 0.30f * fade + 1.0f), gfx::kWhite);
    }
    // The shockwave: a ring of dots racing out over the floor and up the wall.
    if (t < 0.55f) {
      const float rr = 14.0f + t * 170.0f;
      for (uint8_t i = 0; i < 24; ++i) {
        const float a = static_cast<float>(i) * 0.2617994f;
        c.rect(static_cast<int16_t>(bx + cosf(a) * rr),
               static_cast<int16_t>(by + sinf(a) * rr * 0.85f), 2, 2, i & 1 ? kInk : kWarn);
      }
    }
    // Fourteen bits of cabinet, each on its own ballistic arc. The angle and
    // speed come from the bit's index, not from the RNG, so the burst is the
    // same every time and a test can look for it.
    const uint16_t bits[5] = {kPoster, kInk, kAccent, kPoster2, kWarn};
    for (uint8_t i = 0; i < 14; ++i) {
      const float a = -3.14159f + (static_cast<float>(i) + 0.5f) * 0.2244f;   // up and out
      const float sp = 74.0f + static_cast<float>((i * 37) % 70);
      float px = bx + cosf(a) * sp * t;
      float py = by + sinf(a) * sp * t + 150.0f * t * t;
      const int16_t floorY = static_cast<int16_t>(kGroundY - 2 - (i % 3));
      if (py > floorY) py = floorY;
      if (py < 1.0f) continue;
      const int16_t sz = t < 0.7f ? 3 : 2;
      c.rect(static_cast<int16_t>(px), static_cast<int16_t>(py), sz, sz, bits[i % 5]);
    }
    // Smoke, once the ball has gone: three puffs climbing off the wreck.
    if (t > 0.40f) {
      const float u = t - 0.40f;
      for (uint8_t i = 0; i < 3; ++i) {
        const int16_t sx = static_cast<int16_t>(bx - 12 + i * 12 + sinf(u * 3.0f + i) * 3.0f);
        const int16_t sy = static_cast<int16_t>(by - 8.0f - u * 17.0f - i * 5.0f);
        const int16_t rr = static_cast<int16_t>(5.0f + u * 4.5f);
        c.circle(sx, sy, static_cast<int16_t>(rr + 1), kOutline);
        c.circle(sx, sy, rr, kDim);
      }
    }
    // The verdict, once the blast has cleared: in the top band, over the sky,
    // which is the one part of the panel the wreck does not reach.
    if (t > 1.00f) centredOutline(c, "WRECKED!", 64, 5, kWarn, 2);
    if (t > 1.25f) {
      centredOutline(c, "no sweets", 64, 24, kInk, 1);
      centredOutline(c, "no coins", 64, 33, kDim, 1);
    }
    return;
  }

  // --- the sweets ----------------------------------------------------------
  // Each sweet leaves the flap a beat after the one before it, arcs up and
  // settles into a row across the middle; then the caption lands and a few
  // sparkles circle the row.
  const uint8_t n = candy_;
  const int16_t rowY = 34;   // in the sky band, above the machine
  bool landed = true;
  for (uint8_t i = 0; i < n; ++i) {
    const float t0 = 0.15f + static_cast<float>(i) * 0.26f;
    if (t < t0) {
      landed = false;
      continue;
    }
    const float u = t - t0;
    const float p = u < 0.55f ? u / 0.55f : 1.0f;
    if (p < 1.0f) landed = false;
    const float laneX = 64.0f + (static_cast<float>(i) - (n - 1) * 0.5f) * 26.0f;
    const float x = 64.0f + (laneX - 64.0f) * p;
    // Up and over in an arc, then a small bounce as it settles.
    const float bounce =
        p >= 1.0f ? fabsf(sinf((u - 0.55f) * 9.0f)) * 4.0f * expf(-(u - 0.55f) * 4.0f) : 0.0f;
    const float y =
        124.0f + (rowY - 124.0f) * p - 34.0f * sinf(p * 3.14159f) - bounce;
    gfx::hud::sweet(c, static_cast<int16_t>(x), static_cast<int16_t>(y), kSweetColours[i % 3],
                 1.9f);
  }
  if (landed && n > 0) {
    for (uint8_t i = 0; i < 5; ++i) {
      const float a = t * 2.0f + static_cast<float>(i) * 1.2566f;
      const int16_t sx = static_cast<int16_t>(64.0f + cosf(a) * 44.0f);
      const int16_t sy = static_cast<int16_t>(rowY + sinf(a) * 16.0f);
      star(c, sx, sy, 3, i & 1 ? kInk : kAccent);
    }
    char buf[24];
    snprintf(buf, sizeof buf, "%u SWEET%s!", static_cast<unsigned>(n), n == 1 ? "" : "S");
    centredOutline(c, buf, 64, 5, kAccent, 2);
  } else if (landed) {
    centredOutline(c, "no sweets", 64, 5, kDim, 2);
  }
}

void Fight::drawArena(gfx::Canvas& c) const {
  if (phase_ == FightPhase::Bonus) {
    drawBonus(c);
    return;
  }
  const int16_t shakeY = shake_ > 0.0f ? static_cast<int16_t>(sinf(anim_ * 60.0f) * shake_ * 0.5f)
                                       : 0;
  c.fill(kBg);

  // The alley: a wall, a horizon, a floor. Flat bands rather than a gradient -
  // not only because 96 lerped rows cost about 3 ms a frame on the RP2040, but
  // because these panels crush subtle ramps into one flat colour anyway.
  c.rect(0, 18, gfx::kPanelWidth, 34, kSky);
  c.rect(0, 52, gfx::kPanelWidth, 26, kSkyLow);
  c.rect(0, 78, gfx::kPanelWidth, 62, gfx::rgb565(70, 46, 88));
  // One poster, not two: the second was under Calvin every time they fought in
  // that corner, which made it look like scenery he was standing in.
  c.rect(5, 24, 20, 26, kPoster);
  c.rect(7, 27, 16, 19, kBg);
  c.rect(9, 30, 12, 2, kPoster2);
  c.rect(9, 35, 8, 2, kPoster2);
  c.rect(0, static_cast<int16_t>(kGroundY + shakeY), gfx::kPanelWidth, 2, kDim);
  c.rect(0, static_cast<int16_t>(kGroundY + 2 + shakeY), gfx::kPanelWidth,
         static_cast<int16_t>(gfx::kPanelHeight - kGroundY - 2), kFloor);

  // Health, small, at the top: the big ones are on the other panel, but a fight
  // with nothing at the top of the picture feels like a demo.
  bar(c, 4, 3, 46, 6, foeHealth_ / static_cast<float>(kMaxHealth), healthColour(foeHealth_), true);
  bar(c, gfx::kPanelWidth - 50, 3, 46, 6, sisHealth_ / static_cast<float>(kMaxHealth),
      healthColour(sisHealth_));
  // The countdown, here rather than only on the other panel: this is the one the
  // player is looking at while fighting, and a clock they never see is a clock
  // that does not exist. 46 px bars either side leave a 28 px well at the centre
  // for two digits at scale 2 (14 px) and a margin.
  if (phase_ == FightPhase::Fight) {
    char clock[8];
    const unsigned secs = static_cast<unsigned>(roundLeft_ + 0.99f);
    snprintf(clock, sizeof clock, "%02u", secs);
    // White for most of the round, then the warning colour for the last ten
    // seconds. Outlined, because it sits over the sky band as soon as it is two
    // rows tall.
    const uint16_t ink = secs <= 10 ? kWarn : kInk;
    gfx::drawTextOutlined(c, clock, static_cast<int16_t>(64 - gfx::textWidth(clock, 2) / 2), 3, ink,
                          kBg, 2);
  }

  if (phase_ == FightPhase::Title) {
    // The names sit on their own dark card. Over the wall bands, `vs` measured 137
    // against a 140 floor: legible-ish is the failure mode these panels have.
    // High enough to clear Aurora's hair: at y=46 the card's bottom edge cut
    // through it, which read as a printing mistake rather than as a title.
    c.rect(28, 38, 72, 42, kBg);
    c.frameRect(28, 38, 72, 42, kAccent);
    centred(c, "aurora", 64, 42, kInk, 2);
    centred(c, "vs", 64, 54, kAccent, 2);
    centred(c, "calvin", 64, 66, kInk, 2);
    // the two of them, posing, so the title is not just words
    AuroraPose a;
    a.scale = kFighterScale;
    a.facing = 1;
    a.cx = 34;
    a.feetY = kGroundY;
    a.mood = Sis::Smug;
    a.anim = anim_;
    a.victory = true;
    drawAurora(c, a);
    CalvinPose k;
    k.scale = kFighterScale;
    k.facing = -1;
    k.cx = 94;
    k.feetY = kGroundY;
    k.mood = Foe::Laugh;
    k.anim = anim_ * 1.3f;
    drawCalvin(c, k);
    return;
  }

  // The arc and the landing spot, under everything: a toy car in the air is over
  // both of them, but the line it is going to take belongs to the floor.
  const bool carOnShow =
      phase_ == FightPhase::Fight && (foeCarWindup_ > 0.0f || carT_ >= 0.0f);
  if (carOnShow) {
    const float from = carT_ >= 0.0f ? carFromX_ : foeX_;
    const float uNow = carT_ >= 0.0f ? carT_ / kCarFlight : 0.0f;
    // The dots ahead of it: the whole arc while he is winding up, what is left of
    // it once the car is out. Nothing about the throw is hidden.
    for (int i = 1; i <= 9; ++i) {
      const float u = static_cast<float>(i) / 10.0f;
      if (u < uNow + 0.05f) continue;
      const float ax = from + (carToX_ - from) * u;
      const float ah = kCarHandH * (1.0f - u) + kCarApex * 4.0f * u * (1.0f - u);
      c.rect(static_cast<int16_t>(ax) - 1,
             static_cast<int16_t>(kGroundY - ah + shakeY), 2, 2, kAccent);
    }
    // The spot it will land on: a red ring on the floor with a mark blinking in
    // it. It is locked when he raises the car, so the dodge is a step, not a guess.
    const int16_t tx = static_cast<int16_t>(carToX_);
    c.ellipse(tx, static_cast<int16_t>(kGroundY + 4), 11, 4, kPoster);
    c.ellipse(tx, static_cast<int16_t>(kGroundY + 4), 8, 2, kFloor);
    if (fmodf(anim_, 0.4f) < 0.2f) {
      c.rect(tx - 1, static_cast<int16_t>(kGroundY + 3), 2, 3, kInk);
    }
  }

  // Where the car came down, for the fifth of a second after it did: two dashes
  // running outwards along the floor and a puff over them. It is the full stop on
  // a throw - the car used to simply stop being drawn.
  if (phase_ == FightPhase::Fight && carLand_ > 0.0f) {
    const float t = 1.0f - carLand_ / kCarLand;   // 0 at the thud, 1 as it goes
    const int16_t lx = static_cast<int16_t>(carLandX_);
    const int16_t out = static_cast<int16_t>(5.0f + 11.0f * t);
    c.rect(static_cast<int16_t>(lx - out), static_cast<int16_t>(kGroundY + 2 + shakeY), 4, 2,
           kDim);
    c.rect(static_cast<int16_t>(lx + out - 3), static_cast<int16_t>(kGroundY + 2 + shakeY), 4,
           2, kDim);
    if (t < 0.7f) {
      c.rect(static_cast<int16_t>(lx - 1), static_cast<int16_t>(kGroundY - 3 - 4.0f * t + shakeY),
             2, 3, kInk);
    }
  }

  // Fighters. Aurora is drawn second so her fist lands in front of him.
  CalvinPose foe;
  foe.scale = kFighterScale;
  foe.cx = static_cast<int16_t>(foeX_);
  foe.feetY = static_cast<int16_t>(kGroundY - foeY_ + shakeY);
  foe.mood = foeMood_;
  foe.anim = foeAnim_;
  foe.headScale = foeMood_ == Foe::Shocked ? 1.45f : 1.0f;
  foe.squash = foeSquash_;
  foe.midAir = foeY_ > 1.0f;
  foe.lyingDown = phase_ == FightPhase::Won;
  // He looks at her, always: a brother who faced away while being punched would
  // read as a bug in the hit test.
  foe.facing = foeX_ >= sisX_ ? -1 : 1;
  // The punch, as a pose: the arm is cocked back for the wind-up, then at full
  // stretch on the frame the blow lands (foeSwing_ counts down from 1 to 0), and
  // he leans into it. Before this his attack was invisible - the health bar
  // moved on the far panel and the drawing never changed.
  // The same cocked arm for the wind-up of a punch and of a throw: both are "he
  // is about to do something, move".
  foe.windup = (foeWindup_ > 0.0f || foeCarWindup_ > 0.0f) && phase_ == FightPhase::Fight;
  if (foeSwing_ > 0.0f && phase_ == FightPhase::Fight) {
    const float t = foeSwing_ / kFoeSwing;   // 1 at the blow, 0 when it is over
    foe.punchReach = static_cast<int8_t>(2.0f + 12.0f * sinf(t * 1.5707963f));
  }
  {
    int8_t lean = static_cast<int8_t>(foeVx_ * 0.04f);
    if (foe.punchReach > 0) lean = static_cast<int8_t>(lean + (foe.facing > 0 ? 1 : -1));
    foe.lean = lean;
  }
  drawCalvin(c, foe);

  // When he lands one, it has to show on her. `sisHurtFlash_` was set on every
  // hit he landed and then decremented and never drawn, so his flail cost her
  // health on the far panel and did nothing at all on the one being watched.
  if (sisHurtFlash_ > 0.0f && phase_ == FightPhase::Fight) {
    const int16_t hx = static_cast<int16_t>(sisX_);
    const int16_t hy = static_cast<int16_t>(kGroundY - 40.0f * kFighterScale + shakeY);
    star(c, hx, hy, 9, kAccent);
    star(c, static_cast<int16_t>(hx - 8), static_cast<int16_t>(hy + 4), 5, kInk);
    star(c, static_cast<int16_t>(hx + 8), static_cast<int16_t>(hy + 4), 5, kInk);
  }

  AuroraPose sis;
  sis.scale = kFighterScale;
  sis.cx = static_cast<int16_t>(sisX_);
  sis.feetY = static_cast<int16_t>(kGroundY - sisY_ + shakeY);
  sis.mood = sisMood_;
  sis.anim = anim_;
  sis.punchReach = sisPunchTime_ > 0.0f ? 12 : 0;
  sis.ducking = false;
  sis.midAir = sisY_ > 1.0f;
  sis.victory = phase_ == FightPhase::Won;
  // She turns to face him. This is what makes a punch to the left as readable as
  // one to the right.
  sis.facing = foeX_ >= sisX_ ? 1 : -1;
  drawAurora(c, sis);

  // The car itself, over both of them: it is the thing in flight, and if it is
  // about to land on her head it has to be drawn in front of her head. During the
  // telegraph it is held up over his shoulder instead, so the wind-up has a
  // picture too.
  if (phase_ == FightPhase::Fight) {
    const int16_t dir = foeX_ >= sisX_ ? -1 : 1;
    if (carT_ >= 0.0f) {
      const float u = carT_ / kCarFlight > 1.0f ? 1.0f : carT_ / kCarFlight;
      // The shadow on the floor, smaller the higher it is: the cheapest way to
      // say "this thing is in the air and that is where it is above".
      const float h = carHeight();
      const int16_t sr = static_cast<int16_t>(8.0f - h * 0.05f);
      c.ellipse(static_cast<int16_t>(carX()), static_cast<int16_t>(kGroundY + 5 + shakeY),
                sr, 2, gfx::rgb565(64, 42, 82));
      // Nose up while it climbs, level at the top, nose down as it falls: the
      // derivative of the height, which is the arc's own slope.
      const float slope = (u < 0.5f ? -1.0f : 1.0f) * fabsf(0.5f - u) * 2.0f;
      toyCar(c, static_cast<int16_t>(carX()),
             static_cast<int16_t>(kGroundY - h + shakeY), dir, slope);
    } else if (foeCarWindup_ > 0.0f) {
      // Held up and back, waiting to go.
      toyCar(c, static_cast<int16_t>(foeX_ + dir * 14), static_cast<int16_t>(kGroundY - 47 + shakeY),
             dir, -0.6f);
    }
  }

  // Stars orbiting a dizzy head. The single most important effect in the game:
  // it is the picture everyone remembers from a cartoon knockout.
  if (foeDizzy_ > 0.0f || phase_ == FightPhase::Won) {
    const float cy = kGroundY - foeY_ - 34.0f * kFighterScale + shakeY;
    for (uint8_t i = 0; i < kStars; ++i) {
      const float a = anim_ * 5.0f + static_cast<float>(i) * 6.2831853f / kStars;
      const int16_t x = static_cast<int16_t>(foeX_ + cosf(a) * 13.0f);
      const int16_t y = static_cast<int16_t>(cy + sinf(a) * 4.0f);
      star(c, x, y, 3, kAccent);
    }
  }

  // Comic words, outlined so they read over anything.
  for (uint8_t i = 0; i < kMaxComicWords; ++i) {
    const ComicWord& w = words_[i];
    if (w.life <= 0.0f || w.text[0] == '\0') continue;
    int16_t x = static_cast<int16_t>(w.x - gfx::textWidth(w.text, 2) / 2.0f);
    x = keepOnPanel(x, w.text, 2);
  }

  // The special's white frame. One frame, which is all a flash needs to be.
  if (flash_ > 0.0f) {
    c.fill(gfx::rgb565(255, 250, 230));
  }

  // Combo, on the arena where the eye already is: a flame and a multiplier,
  // the same pair panel B shows, because the two panels are one game.
  if (combo_ > 1) {
    char buf[8];
    snprintf(buf, sizeof buf, "x%u", static_cast<unsigned>(combo_));
    const int16_t w = gfx::textWidth(buf, 2);
    const int16_t left = static_cast<int16_t>(64 - (w + 16) / 2);
    gfx::hud::flame(c, static_cast<int16_t>(left + 6), 36, 16, combo_ >= 5 ? kPoster : kAccent);
    centredOutline(c, buf, static_cast<int16_t>(left + 16 + w / 2), 26, kAccent, 2);
  }
}

// ---------------------------------------------------------------------------
// panel B: the commentary
// ---------------------------------------------------------------------------

const uint16_t* Fight::portraitPixels(bool calvin) const {
  if (calvin) {
    if (!portraitFoeValid_ || portraitFoe_ != foeMood_) {
      gfx::Canvas box(portraitPix_[1], kPortraitW, kPortraitH);
      box.fill(kBg);
      drawCalvinPortrait(box, 0, 0, foeMood_, 0.0f);
      portraitFoe_ = foeMood_;
      portraitFoeValid_ = true;
    }
    return portraitPix_[1];
  }
  if (!portraitSisValid_ || portraitSis_ != sisMood_) {
    gfx::Canvas box(portraitPix_[0], kPortraitW, kPortraitH);
    box.fill(kBg);
    drawAuroraPortrait(box, 0, 0, sisMood_, 0.0f);
    portraitSis_ = sisMood_;
    portraitSisValid_ = true;
  }
  return portraitPix_[0];
}

bool Fight::smackReadyPulse() const { return fmodf(anim_, 0.44f) < 0.22f; }

uint8_t Fight::sweetPop() const {
  const float f = sweetFlash_ * 20.0f;
  if (f <= 0.0f) return 0;
  if (f >= 9.0f) return 9;
  return static_cast<uint8_t>(f);
}

uint32_t Fight::hudSignature() const {
  uint32_t h = 2166136261u;
  const auto mix = [&h](uint32_t v) {
    h ^= v;
    h *= 16777619u;
  };
  mix(static_cast<uint32_t>(phase_));
  mix(static_cast<uint32_t>(sisMood_));
  mix(static_cast<uint32_t>(foeMood_));
  mix(sisHealth_);
  mix(foeHealth_);
  mix(meter_);
  mix(combo_);
  // The same expression the clock text is built from, so the signature changes
  // exactly when the digits do.
  mix(static_cast<uint32_t>(roundLeft_ + 0.99f));
  // The footer line changes on its own schedule - it tells the player what to
  // press for the first seconds of a round and then stops - and missing it here
  // left ten rows of the previous hint on the panel. Found by the test that
  // compares a skipped panel against a full redraw.
  for (const char* p = hint(); *p != '\0'; ++p) {
    mix(static_cast<uint32_t>(static_cast<uint8_t>(*p)));
  }
  mix(foeBolt_ > 0.0f ? 1u : 0u);
  mix(endedOnClock_ ? 1u : 0u);
  mix(machineHealth_);
  mix(candy_);
  mix(static_cast<uint32_t>(bonusLeft_ + 0.99f));
  mix(machineBroke_ ? 1u : 0u);
  mix(bonusHits_);
  mix(bonusMisses_);
  // The two things that move on their own, on the same quantised number the
  // drawing uses: the flash on a full meter and the pop on the newest socket.
  mix(meter_ >= 100 ? (smackReadyPulse() ? 1u : 0u) : 0u);
  mix(sweetPop());
  return h;
}

void Fight::drawHud(gfx::Canvas& c) const {
  c.fill(kBg);

  if (phase_ == FightPhase::Bonus) {
    // The top band is the same pair of pictures the minigames use: the thing
    // being hit, with its bar, and the draining hourglass with the clock. The
    // little cabinet is the label - the word "machine" was doing that job and
    // 16 px of drawing does it without a word.
    cabinetIcon(c, 4, 1, machineBroke_);
    bar(c, 22, 6, 66, 9, machineHealth_ / static_cast<float>(kMachineHealth),
        machineHealth_ > 20 ? kGood : kWarn);
    gfx::hud::clock(c, bonusLeft_ > 0.0f ? bonusLeft_ : 0.0f, kBonusSeconds);

    // Three sockets, one per sweet the payout can reach. A socket is filled for
    // every sweet the timed hits are worth right now - sweetsFor is the same
    // table the payout uses, so the sockets cannot promise something the result
    // screen will not pay. The newest one pops for a moment when it is earned.
    const uint8_t onCourse = bonusLeft_ <= 0.0f ? candy_ : candySoFar();
    const uint8_t pop = sweetPop();
    for (uint8_t i = 0; i < kMaxSweets; ++i) {
      const int16_t sx = static_cast<int16_t>(36 + i * 28);
      if (i < onCourse) {
        const bool newest = i + 1 == onCourse && pop > 0;
        const float s = newest ? 2.8f + 0.03f * static_cast<float>(pop) : 2.8f;
        gfx::hud::sweet(c, sx, 44, kSweetColours[i % 3], s);
      } else {
        gfx::hud::sweet(c, sx, 44, kSweetOff, 2.8f);
      }
    }

    char buf[24];
    if (machineBroke_) {
      centred(c, "it blew up!", 64, 66, kWarn, 2);
      centred(c, "no sweets", 64, 86, kDim, 2);
    } else if (bonusLeft_ <= 0.0f) {
      // The whistle has gone: this is the payout, in the same words the result
      // screen will use in a moment, so the two are not telling different
      // stories.
      if (candy_ > 0) {
        snprintf(buf, sizeof buf, "%u SWEET%s!", static_cast<unsigned>(candy_),
                 candy_ == 1 ? "" : "S");
        centred(c, buf, 64, 66, kAccent, 2);
        centred(c, "for your rat", 64, 88, kInk, 1);
      } else {
        centred(c, "no sweets", 64, 66, kDim, 2);
        centred(c, "next time!", 64, 88, kDim, 1);
      }
    } else {
      // The timed hits as pips: nine pips is all three sweets, so the row fills
      // as the sockets do. There is no tally of misses any more - the arena
      // already flashes the miss on the frame it happens, which is when the
      // player needs to see it.
      const uint8_t hits = bonusHits_ > kSweetsForThree ? kSweetsForThree : bonusHits_;
      gfx::hud::pips(c, 64 - 36, 70, kSweetsForThree, hits, kGood, 9, 3);
    }
    centred(c, hint(), 64, 148, kDim, 1);
    return;
  }

  constexpr int16_t kPortraitY = 9;
  constexpr int16_t kPortraitB = 76;
  c.blit(2, kPortraitY, portraitPixels(false), kPortraitW, kPortraitH);
  c.blit(kPortraitB, kPortraitY, portraitPixels(true), kPortraitW, kPortraitH);
  c.frameRect(2, kPortraitY, kPortraitW, kPortraitH, kDim);
  c.frameRect(kPortraitB, kPortraitY, kPortraitW, kPortraitH, kDim);
  centred(c, "big sis battle", 64, 2, kAccent, 1);

  char buf[24];
  // The clock and "vs" live in the gap between the portraits, on their own dark
  // column. Without the backing, Calvin's hair grew under the word and the
  // contrast guard measured 137 against a 140 floor - which is exactly the kind
  // of "just about readable" that these panels punish. The hourglass under the
  // digits is the same one every game has.
  c.rect(53, 16, 22, 46, kBg);
  const unsigned roundSecs = roundLeft_ > 0.0f ? static_cast<unsigned>(roundLeft_ + 0.99f) : 0u;
  snprintf(buf, sizeof buf, "%02u", roundSecs);
  centred(c, buf, 64, 19, kAccent, 2);
  // The sand runs off the same whole second the digits show, so the skipped
  // redraw cannot leave a sand level behind (see Fight::hudSignature).
  gfx::hud::hourglass(c, 60, 32, 9, 10, static_cast<float>(roundSecs) / kRoundSeconds);
  centred(c, "vs", 64, 46, kDim, 2);

  // Health, with the number a player can actually read.
  const int16_t kBarsY = 64;
  bar(c, 2, kBarsY, 50, 7, sisHealth_ / static_cast<float>(kMaxHealth), healthColour(sisHealth_));
  bar(c, 76, kBarsY, 50, 7, foeHealth_ / static_cast<float>(kMaxHealth),
      healthColour(foeHealth_), true);
  snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(sisHealth_));
  gfx::drawText(c, buf, 4, 74, kInk, 2);
  snprintf(buf, sizeof buf, "%u", static_cast<unsigned>(foeHealth_));
  gfx::drawText(c, buf, static_cast<int16_t>(126 - gfx::textWidth(buf, 2)), 74, kInk, 2);

  // The result, where the player is already looking after the last punch.
  // "aurora wins" after a timeout is a lie about how it ended, so a timeout says
  // so first, on its own line, and the win line stays the same either way.
  if (endedOnClock_ && (phase_ == FightPhase::Won || phase_ == FightPhase::Lost)) {
    centred(c, "time up!", 64, 80, kWarn, 1);
  }
  if (phase_ == FightPhase::Won) {
    centred(c, "aurora wins!", 64, 88, kAccent, 2);
  } else if (phase_ == FightPhase::Lost) {
    centred(c, "calvin wins?!", 64, 88, kAccent, 2);
  }

  // The smack meter: a fist at its left, gold when it is loaded, and the bar
  // flashes when it is full. The fist is the label (it used to be the word
  // "smack") and the flash is the ready (it used to be the word "ready!").
  const bool ready = meter_ >= 100;
  gfx::hud::fist(c, 14, 118, 5, ready ? kAccent : kDim);
  bar(c, 26, 112, 96, 10, meter_ / 100.0f, ready ? kAccent : kGood);
  if (ready && smackReadyPulse()) c.frameRect(25, 111, 98, 12, kAccent);
  // A combo is a flame and a multiplier, the arcade shorthand for "how many in
  // a row" - which is what this line used to spell out.
  if (combo_ > 1) {
    snprintf(buf, sizeof buf, "x%u", static_cast<unsigned>(combo_));
    const int16_t w = gfx::textWidth(buf, 2);
    const int16_t left = static_cast<int16_t>(64 - (w + 16) / 2);
    gfx::hud::flame(c, static_cast<int16_t>(left + 6), 140, 15, combo_ >= 5 ? kPoster : kAccent);
    gfx::drawText(c, buf, static_cast<int16_t>(left + 16), 130, kGood, 2);
  }

  // The one moment the player needs a word: he has bolted and the game is now a
  // chase. Same row as the hint, in the accent colour, because it replaces it.
  if (foeBolt_ > 0.0f && phase_ == FightPhase::Fight) {
    centred(c, "catch him!", 64, 144, kAccent, 2);
  } else {
    // On the result screen the hint is the arcade's continue prompt, and it must
    // not be replaced by a chase that has already been won.
    centred(c, hint(), 64, 144, phase_ == FightPhase::Fight ? kDim : kAccent, 2);
  }
}

}  // namespace app
}  // namespace tama
