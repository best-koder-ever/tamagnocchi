// Host-side sanity tests for the platform-independent pet rules.
// Build & run:
//   g++ -std=c++17 -Wall -Wextra -Iinclude src/tamagotchi.cpp test/host/main.cpp -o host_test
//   ./host_test
#include <cmath>
#include <cstdio>

#include "tamagotchi.h"

namespace {

int failures = 0;

void check(bool condition, const char* what) {
  if (condition) {
    std::printf("ok   %s\n", what);
  } else {
    ++failures;
    std::printf("FAIL %s\n", what);
  }
}

bool near(float actual, float expected, float eps = 0.01f) {
  return std::fabs(actual - expected) <= eps;
}

}  // namespace

int main() {
  {
    tama::Pet pet;
    check(pet.isAlive(), "new pet is alive");
    check(near(pet.hunger(), 30.0f), "new pet hunger starts at 30");
    check(near(pet.health(), 100.0f), "new pet health starts at 100");
    check(pet.mood() == tama::Mood::Happy, "new pet is happy");
  }

  {
    tama::Pet pet;
    pet.update(600.0f);  // 10 minutes awake
    check(near(pet.hunger(), 70.0f), "hunger grows 4/min while awake");
    check(near(pet.happiness(), 50.0f), "happiness drains 3/min");
    check(near(pet.energy(), 65.0f), "energy drains 2.5/min");
    check(pet.mood() == tama::Mood::Hungry, "hungry pet reports HUNGRY");
  }

  {
    tama::Pet pet;
    pet.update(600.0f);
    check(pet.feed(), "feeding a hungry pet works");
    check(near(pet.hunger(), 40.0f), "feeding removes 30 hunger");
  }

  {
    tama::Pet pet;
    while (pet.feed()) {
    }
    check(!pet.feed(), "feeding a full pet is rejected");
  }

  {
    tama::Pet pet;
    check(pet.play(), "playing works");
    check(near(pet.happiness(), 100.0f), "play adds happiness (capped at 100)");
    check(near(pet.energy(), 80.0f), "play costs 10 energy");
    check(near(pet.hunger(), 35.0f), "play costs 5 extra hunger");
  }

  {
    tama::Pet pet;
    pet.update(33.0f * 60.0f);
    check(pet.energy() < 10.0f, "energy runs out after ~33 minutes");
    check(!pet.play(), "exhausted pet refuses to play");
  }

  {
    tama::Pet pet;
    pet.update(20.0f * 60.0f);
    const float tired = pet.energy();
    check(pet.toggleSleep(), "pet can go to sleep");
    check(pet.isSleeping(), "pet reports sleeping");
    check(!pet.feed(), "sleeping pet is not fed");
    check(!pet.play(), "sleeping pet does not play");
    pet.update(600.0f);
    check(pet.energy() > tired, "energy recovers while sleeping");
    check(pet.mood() == tama::Mood::Sleepy, "sleeping pet reports SLEEPY");
    pet.toggleSleep();
    check(!pet.isSleeping(), "pet can wake up");
  }

  {
    tama::Pet pet;
    for (int i = 0; i < 180; ++i) {
      pet.update(60.0f);  // 3 hours of neglect
      if (!pet.isAlive()) break;
    }
    check(!pet.isAlive(), "neglect eventually kills the pet");
    check(pet.mood() == tama::Mood::Dead, "dead pet reports R.I.P.");
    check(!pet.feed(), "dead pet cannot be fed");
    check(!pet.play(), "dead pet cannot play");
    check(!pet.toggleSleep(), "dead pet cannot sleep");
    const float healthBefore = pet.health();
    pet.update(600.0f);
    check(near(pet.health(), healthBefore), "dead pet stops aging");

    pet.reset();
    check(pet.isAlive() && near(pet.hunger(), 30.0f), "reset revives the pet");
  }

  if (failures == 0) {
    std::printf("\nAll checks passed.\n");
    return 0;
  }
  std::printf("\n%d check(s) failed.\n", failures);
  return 1;
}
