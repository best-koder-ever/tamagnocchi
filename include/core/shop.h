// Coins, items and the shop. Pure logic: no storage, no display.
//
// Buying is a *transaction* (plan 8.1): tryBuy() never mutates the wallet it is
// given. The caller applies the result only after the save has succeeded, so a
// power cut can never charge for an item that was not persisted.
#pragma once

#include <cstdint>

namespace tama {

enum class ItemKind : uint8_t { Food, Health, Toy, Accessory, Scenery };

struct ItemDef {
  uint8_t id;
  const char* name;
  ItemKind kind;
  uint16_t price;
  int8_t hunger;      // effect, applied on use
  int8_t happiness;
  int8_t hearts;      // heart-restoring items
  uint8_t maxStack;   // 0 = durable (own once), >0 = consumable stack limit
};

const ItemDef* catalogue();
uint8_t catalogueSize();
const ItemDef* findItem(uint8_t id);

struct Wallet {
  uint32_t coins = 0;
  uint64_t owned[2] = {0, 0};      // bitmask for up to 128 items
  uint8_t inventory[8] = {0};      // consumable counts, indexed by inventorySlot
  uint8_t equipped[3] = {0};       // head, body, scenery (0 = nothing)

  bool owns(uint8_t id) const;
  void markOwned(uint8_t id);
  uint8_t count(uint8_t id) const;
  void addCount(uint8_t id, int8_t delta);
  void equip(uint8_t id);
  uint8_t equippedAt(uint8_t slot) const;
};

// Which inventory slot an item uses, or -1 for durables.
int inventorySlot(uint8_t id);

// Returns false when the item is unknown, already owned (durable), at stack
// limit, or unaffordable. On true, `out` holds the new wallet and `current` is
// untouched.
bool tryBuy(const Wallet& current, uint8_t itemId, Wallet& out);

// Use one of a consumable. Returns false if not owned.
bool consume(const Wallet& current, uint8_t itemId, Wallet& out);

// Coin payout for a minigame run (plan 6.2): 1 coin per 100 points, min 1,
// plus a 50% bonus the first time you play a given game on a given day.
uint32_t payoutForScore(uint32_t score, bool firstTimeToday);

// Soft daily cap applied by the caller; exposed so the number lives in one place.
constexpr uint32_t kDailyCoinCap = 300;
// The stats screen prints "today N of CAP" in the 6x10 font, where 16 characters
// are 126 of the panel's 128 pixels. Three digits each way is what that fits;
// a larger cap would be silently clipped, so it fails here instead.
static_assert(kDailyCoinCap <= 999, "the stats screen cannot print a four-digit daily cap");

}  // namespace tama
