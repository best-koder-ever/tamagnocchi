// AURORA VS CALVIN - BIG SIS BATTLE!
//
// A tiny arcade fight: a big sister and her little brother, a narrow alley of a
// panel, and a lot of cartoon violence with no blood in it.
//
// Deliberately not a fighting game engine. There is no frame data, no blocking,
// no combos to learn, no round system and no menu. Aurora punches, Calvin gets
// hit in a funny way, and the joke is the animation. Everything else is the
// minimum needed to hang that joke on.
//
// Three states and nothing else: Title -> Fight -> Won/Lost -> Title.
//
// Layout. The toy has two portrait panels, so the arena is on panel A (the one
// the rat uses) and the commentary - two portraits, two health bars, the special
// meter and a combo counter - is on panel B. That is the arcade cabinet split:
// the picture above, the instrument panel below.
//
// The fighters are drawn from primitives rather than from sprite sheets. That is
// the same decision the rat makes, and here it is not a compromise: the whole
// point is squash-and-stretch and a head that inflates on impact, and a drawn
// ellipse can do that in one expression where a sprite sheet needs eight frames.
// It also costs no RAM, which on a 264 KB micro is the difference between a game
// and a plan.
#pragma once

#include <stdint.h>

#include "core/minigame.h"   // Input
#include "core/sfx.h"
#include "gfx/canvas.h"

namespace tama {
namespace app {

// What Aurora is doing. The fighter on panel A is drawn from this.
enum class Foe : uint8_t {
  Smirk,
  Laugh,
  Surprised,
  Shocked,
  Dizzy,
  Upset,
};

// Aurora's own expressions, which only panel B's portrait really shows.
// Annoyed is one hit from her brother; Furious is two inside the anger window.
// Hurt is the quarter second of the hit itself, and it comes before both: the
// face she makes when something lands on her, which is not the same thing as
// being cross about it.
enum class Sis : uint8_t {
  Focused,
  Yell,
  Smug,
  Annoyed,
  Furious,
  Hurt,
};

// Title -> Fight -> Won -> Bonus -> (the app pays out and leaves). A loss skips
// the bonus: the machine is the winner's spoils.
enum class FightPhase : uint8_t { Title, Fight, Won, Lost, Bonus };

// How Calvin behaves. He is slow enough to walk down until he panics, and then
// he is not: the fight is a chase with pauses, not a punching bag.
constexpr float kSisWalkSpeed = 62.0f;    // hers, and the cap on any push she takes
constexpr float kFoeWalkSpeed = 26.0f;    // his lazy shuffle, against her 62
constexpr float kFoeBoltSpeed = 132.0f;   // faster than she can walk
constexpr uint8_t kHitsToBolt = 5;        // "a couple of hits" and he is off
constexpr float kBoltSeconds = 3.2f;
// A bolt cannot be cancelled in its first moments. Without this he bolts from
// arm's length - she just punched him, so she is in arm's length - and the next
// punch lands 0.2 s later and the chase is over before it started. The window is
// the leap: he springs clear, and from then on he is fair game.
constexpr float kBoltGrace = 0.5f;
constexpr float kFoeTiredSeconds = 0.8f;  // out of puff once he is caught
// The swing, as the player sees it. The arm is at full stretch on the frame the
// wind-up ends - the same frame the blow lands - and snaps back over this long.
// Without it his whole attack was a health bar moving on the other panel.
constexpr float kFoeSwing = 0.22f;
// One hit from him is Annoyed. A second inside this window is Furious: the
// hard-eyed scowl and the steam. It decays on its own.
constexpr uint8_t kSisHitsToFury = 2;
constexpr float kSisRageSeconds = 1.8f;
// How long the face of the hit itself lasts: eyes shut, mouth open. On its own
// clock, so it plays before Annoyed or Furious rather than instead of them - the
// hit happens, then she decides how she feels about it.
constexpr float kSisHurtFace = 0.30f;
// The deliberate swing: he plants his feet, winds up so the swing can be seen
// coming, and lands it about half the time. Worth more than a swipe, so that
// being hit by him registers on a 170-point health bar.
constexpr uint8_t kFoeHitDamage = 9;

// The toy car. Out of arm's reach his fists are useless, so he picks up the one
// thing he owns and throws it: up over her head and down again, which is the
// whole reason there is a stick on this toy. He raises it first with his feet
// planted and the whole arc on the floor, and the arc lands where she was
// standing when he raised it - so the dodge is to take a step, not to guess.
constexpr float kCarWindup = 0.55f;     // the telegraph: car raised, arc drawn
// Raised to 1.15 s from 0.85: at the old speed the car crossed the 96 px arena in
// a little over half a second, which was not enough time to see it coming and get
// out of the way even with the ring on the floor.
constexpr float kCarFlight = 1.15f;     // and how long it hangs in the air
constexpr uint8_t kCarDamage = kFoeHitDamage * 2;   // twice a punch, as asked
constexpr float kCarReach = 12.0f;      // half-width of the hit box at her feet
constexpr float kCarCool = 6.0f;        // before he may reach for another one
constexpr float kCarLand = 0.22f;       // and the puff of dust where it comes down
constexpr float kCarMinGap = 34.0f;     // out of her punching reach, or he would
                                        // just hit her with his fist instead
constexpr float kCarHandH = 42.0f;      // the height it leaves his hand, px
constexpr float kCarApex = 72.0f;       // and how much higher the top of the arc
// Those two put the top of the arc at 95 px - 33 px over the 62 px she stands, and
// a third of the way up the alley - so the car sails high over her head, hangs
// there long enough to be watched, and comes down on the spot the ring marks. It
// was 44 (a 67 px top), which was a flat line to the eye. The ring is the hit box:
// step out of it and the car lands on the floor.

// A round is about two thirds landing punches and one third chasing him, so this
// is set from the measured rate rather than from the old trade-blows estimate: at
// 240 every round ran into the forty-five second clock, which is the one thing
// the brief rules out.
constexpr uint16_t kMaxHealth = 170;

// A comic word, floating up and out.
struct ComicWord {
  char text[8] = {0};
  float x = 0.0f;
  float y = 0.0f;
  float age = 0.0f;
  float life = 0.7f;
};

// The HUD portrait boxes. The cache is sized from them, so they live here.
constexpr int16_t kPortraitW = 50;
constexpr int16_t kPortraitH = 52;

constexpr uint8_t kMaxComicWords = 4;
// Stars orbiting a dizzy head.
constexpr uint8_t kStars = 5;

// The bonus stage: ten seconds of two children versus a vending machine.
// Only her punches take its health down; his are for the noise.
constexpr float kBonusSeconds = 10.0f;
// How long after the tenth second the finish scene is held: sweets flying out
// of the flap and settling into a row with the count, or the machine coming
// apart. The payout screen used to follow 1.1 s after the whistle, which read as
// the result being skipped; 2.6 s is long enough to see what was won.
constexpr float kBonusHold = 2.6f;
// Where they stand and how big they are, published because the bonus stage has to
// promise the machine is taller than Aurora and that is a testable number.
constexpr int16_t kGroundY = 140;      // the floor both stages happen on
constexpr float kFighterScale = 1.3f;  // the arena's size; a portrait uses 1.7-1.9
constexpr uint8_t kMachineHealth = 100;
constexpr uint8_t kMachineHitDamage = 7;   // every punch, hit or miss: the 15th breaks it
constexpr float kFoeBonusPunch = 0.95f;    // his own cadence, for show
// The timing gate, the same shape as Beat Drop: a marker sweeps the length of a
// track and only a press while it is in the green half of the middle counts as a
// hit. A press anywhere else is a punch on the steel: it dents the cabinet like
// any other, but it earns no sweet, so mashing the button wrecks it for nothing.
constexpr float kBonusSweepFast = 0.80f;   // sweeps per second
constexpr float kBonusSweepSlow = 1.05f;
constexpr float kBonusGreen = 0.09f;       // half-width of the green, 0..1 of the track
constexpr int16_t kMachineW = 34;
constexpr int16_t kMachineH = 90;
// Sweets come from timed hits, not from what is left of the cabinet. Measured on
// the sim, a player who never misses gets 9 to 11 of them, so these are a sloppy,
// a steady and a sharp player. A wreck pays nothing at all.
constexpr uint8_t kSweetsForOne = 3;
constexpr uint8_t kSweetsForTwo = 6;
constexpr uint8_t kSweetsForThree = 9;
constexpr uint8_t kMaxSweets = 3;   // the most the bonus stage can pay

class Fight {
 public:
  // `seed` decides Calvin's whole personality for this round: the AI is a
  // deterministic function of it, so a test can replay a match exactly.
  void begin(uint32_t seed);
  void update(const Input& in, float dt);
  // Which panel gets drawn is the caller's business, not this file's.
  void drawArena(gfx::Canvas& c) const;
  void drawHud(gfx::Canvas& c) const;

  // Everything `drawHud` puts on the panel, boiled down to one number. The HUD
  // changes about once a second - the clock ticks, health and the meter move on
  // a hit - but the shell used to redraw it thirty times a second, and drawing
  // panel B was half the cost of a fight frame. Equal signatures mean the panel
  // would come out pixel for pixel the same, so it can be left alone.
  uint32_t hudSignature() const;

 private:
  // Both portraits, as they last came out. A portrait is the excuse for the
  // whole game - the expression is the joke - so it has to be redrawn whenever
  // the mood changes, and a mood changes on a hit. But the HUD also redraws for
  // the clock and the health numbers, and re-rasterising 4000 pixels of face for
  // a clock tick was the difference between a frame inside the budget and one
  // over it. 5.2 kB each, to save a few milliseconds a few times a second.
  const uint16_t* portraitPixels(bool calvin) const;
  mutable uint16_t portraitPix_[2][kPortraitW * kPortraitH] = {};
  mutable Sis portraitSis_ = Sis::Focused;
  mutable Foe portraitFoe_ = Foe::Smirk;
  mutable bool portraitSisValid_ = false;
  mutable bool portraitFoeValid_ = false;

 public:

  FightPhase phase() const { return phase_; }
  // The sound this frame produced, or Sfx::Count for silence. Drained by the
  // caller, so the audio layer stays outside the game.
  Sfx takeSfx();

  // Panel B's portrait is that sister's face: the same expression Aurora is
  // wearing, chosen so a test can assert the two panels agree.
  Sis sisMood() const { return sisMood_; }
  Foe foeMood() const { return foeMood_; }

  uint8_t foeHealth() const { return foeHealth_; }
  uint8_t sisHealth() const { return sisHealth_; }
  uint8_t meter() const { return meter_; }
  uint8_t combo() const { return combo_; }
  uint16_t hits() const { return hits_; }
  uint16_t foeSwings() const { return swings_; }
  bool endedOnClock() const { return endedOnClock_; }
  void startBonus();
  uint8_t machineHealth() const { return machineHealth_; }
  float bonusMarker() const { return mark_; }
  uint8_t bonusHits() const { return bonusHits_; }
  uint8_t bonusMisses() const { return bonusMisses_; }
  uint8_t candyWon() const { return candy_; }
  // What the candy row at the top of the arena is showing right now: the sweets
  // the timed hits so far would pay, on the same table as the payout.
  uint8_t candySoFar() const;
  bool machineBroke() const { return machineBroke_; }
  // True once the ten seconds and the hold have run: the app pays out then.
  bool bonusFinished() const { return bonusLeft_ <= -kBonusHold; }
  // What the run is worth to Session::award, which pays a coin per ten points.
  // Hits are the part she earned; the win bonus is paid for the whole fight, not
  // for the last punch. The bonus stage adds its haul on top.
  uint32_t score() const {
    // 4 a hit rather than 5: at 5 plus a 40 bonus a good win scored 210, which
    // paid 37 coins with the first-of-the-day and spirit multipliers - the top of
    // the band and more than a minigame is worth for a fraction of the effort in
    // coins per second. This lands a win on about 16 before multipliers.
    // Won *or* Bonus: by the time the app pays out, a win is in the bonus stage,
    // where a check for Won alone silently dropped the win bonus.
    const bool won = phase_ == FightPhase::Won || phase_ == FightPhase::Bonus;
    return static_cast<uint32_t>(hits_) * 4u + (won ? 30u : 0u);
  }
  // Which side of her the last landed punch came from: +1 he was to her right,
  // -1 to her left, 0 nothing has landed. She turns to face him, so both must
  // happen in a round - that is the whole point of the symmetric reach test.
  int8_t lastHitSide() const { return lastHitSide_; }
  float roundLeft() const { return roundLeft_; }

  // Calvin bolts after a couple of punches: he is faster than she can walk, so
  // the player has to chase him down, and a punch that lands while he is bolting
  // ends it. Both facts are visible here so the tests can hold them.
  bool foeBolting() const { return foeBolt_ > 0.0f; }
  // His attack, as a test can see it: the telegraph, the arm coming out, and
  // how many hits of his she is currently angry about.
  bool foeSwinging() const { return foeSwing_ > 0.0f; }
  bool foeWindingUp() const { return foeWindup_ > 0.0f; }
  // The toy car, as a test can see it. `carInFlight` is the flight itself;
  // `carWindingUp` is the telegraph before it, when the arc and the target ring
  // are on the floor and the dodge is still free.
  bool carInFlight() const { return carT_ >= 0.0f; }
  bool carWindingUp() const { return foeCarWindup_ > 0.0f; }
  float carX() const;            // where the car is right now, px on the panel
  float carHeight() const;       // and how far above the floor it is
  float carTargetX() const { return carToX_; }
  uint8_t carThrows() const { return carThrows_; }
  uint8_t sisHitsTaken() const { return sisHitsTaken_; }
  float foePosition() const { return foeX_; }
  float sisPosition() const { return sisX_; }
  float foeStamina() const { return foeTired_; }
  float foeBoltSpeed() const { return kFoeBoltSpeed; }

  // One line telling the player what to press, for the title and for the first
  // seconds of a round.
  const char* hint() const;

  // The input a competent player would give, so the simulator and the hardware
  // tests can play this like a person instead of flailing at it.
  bool demoInput(Input& out) const;

 private:
  void startRound();
  void punch(bool special);
  void hitFoe(uint8_t damage, float push);
  // The one place that decides what it looks like when he lands one.
  void takeSisHit(uint8_t damage, float wordX, float wordY);
  // Focused, Annoyed or Furious, from how many of his hits she is still cross
  // about. Every place that would otherwise write Sis::Focused asks this.
  Sis rageMood() const;
  void comicWord(float x, float y);
  void tickBonus(const Input& in, float dt);
  void drawBonus(gfx::Canvas& c) const;
  // The finish scene after the whistle, driven by t = -bonusLeft_ (0..kBonusHold).
  void drawBonusFinish(gfx::Canvas& c, float t) const;
  // The two things on panel B that move without any state changing: the flash
  // on a full smack meter and the pop on the newest sweet socket. Both are one
  // quantised number, and hudSignature mixes the same two - a skipped redraw
  // cannot leave a stale frame behind.
  bool smackReadyPulse() const;
  uint8_t sweetPop() const;
  void tickFoe(float dt);
  void tickEffects(float dt);
  uint32_t rand();
  float range01();

  FightPhase phase_ = FightPhase::Title;
  float phaseTime_ = 0.0f;
  float roundLeft_ = 0.0f;

  // Aurora. x is her feet, y is how high off the floor she is.
  float sisX_ = 34.0f;
  float sisY_ = 0.0f;
  float sisVx_ = 0.0f;
  float sisVy_ = 0.0f;
  bool sisDucking_ = false;
  bool sisPunching_ = false;
  float sisPunchTime_ = 0.0f;
  float sisHurtFlash_ = 0.0f;
  float sisHurtFace_ = 0.0f;    // seconds left of the face of the hit itself
  uint8_t sisHealth_ = 240;
  Sis sisMood_ = Sis::Focused;
  uint8_t sisHitsTaken_ = 0;    // his hits since she last calmed down
  float sisRage_ = 0.0f;        // seconds of being cross left

  // Calvin.
  float foeX_ = 92.0f;
  float foeY_ = 0.0f;
  float foeVx_ = 0.0f;
  float foeVy_ = 0.0f;
  float foeSquash_ = 1.0f;      // 1 = normal, >1 = squashed flat
  float foeStun_ = 0.0f;        // seconds left unable to act
  float foeDizzy_ = 0.0f;
  float foeTaunt_ = 0.0f;
  float foeDecision_ = 0.0f;    // seconds until the next AI decision
  float foeBolt_ = 0.0f;        // seconds left of "ran away, catch me"
  float foeTired_ = 0.0f;       // seconds left of standing still and puffing
  float foeLeapCool_ = 0.0f;    // so a cornered bolt does not become a pogo stick
  uint8_t hitsSinceBolt_ = 0;
  float foeSwipe_ = 0.0f;       // cooldown on his flail
  float foeAttackCool_ = 0.0f;  // seconds before he may wind up another swing
  float foeWindup_ = 0.0f;      // >0: feet planted, the swing lands when this hits 0
  float foeSwing_ = 0.0f;       // >0: the arm is out, counting down from kFoeSwing
  uint16_t swings_ = 0;         // swings he has thrown this round
  // The toy car: the cooldown, the telegraph, and the arc in the air. `carT_`
  // is -1 when there is no car; otherwise it runs 0..kCarFlight. Where it
  // started and where it is aimed are fixed when he raises it.
  float foeCarCool_ = 0.0f;
  float foeCarWindup_ = 0.0f;
  float carT_ = -1.0f;
  float carFromX_ = 0.0f;
  float carToX_ = 0.0f;
  uint8_t carThrows_ = 0;
  // The dust where it came down, so a throw ends in a thud and not in a car
  // blinking out of existence.
  float carLand_ = 0.0f;
  float carLandX_ = 0.0f;
  bool endedOnClock_ = false;   // the round ran out rather than ending in a knockout
  // The bonus stage.
  float bonusLeft_ = kBonusSeconds;
  uint8_t machineHealth_ = kMachineHealth;
  float sisBonusPunch_ = 0.0f;   // her arm, in the bonus
  float foeBonusPunch_ = 0.0f;   // his arm
  float sweetFlash_ = 0.0f;      // the newest candy on the row pops for this long
  float machineShake_ = 0.0f;
  uint8_t candy_ = 0;
  bool machineBroke_ = false;
  // The timing gate.
  float mark_ = 0.5f;        // 0..1 along the track
  float markDir_ = 1.0f;
  float sweep_ = 0.9f;       // sweeps per second
  bool lastDown_ = false;    // the button a frame ago, so only a fresh press counts
  uint8_t bonusHits_ = 0;
  uint8_t bonusMisses_ = 0;
  uint8_t foeHealth_ = 240;
  Foe foeMood_ = Foe::Smirk;

  uint8_t meter_ = 0;           // 0..100, the BIG SISTER SMACK
  uint8_t combo_ = 0;
  float comboTime_ = 0.0f;
  uint16_t hits_ = 0;
  int8_t lastHitSide_ = 0;

  float punchCooldown_ = 0.0f;
  float flash_ = 0.0f;          // the special attack's white frame
  float shake_ = 0.0f;
  float anim_ = 0.0f;
  float foeAnim_ = 0.0f;
  Sfx queued_ = Sfx::Count;
  uint32_t rng_ = 1;

  ComicWord words_[kMaxComicWords] = {};
  uint8_t nextWord_ = 0;
};

}  // namespace app
}  // namespace tama
