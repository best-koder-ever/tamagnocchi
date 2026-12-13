#include "core/shop.h"

namespace tama {
namespace {

// Prices and effects come straight from the plan (sect. 6.3). Cheap floor item
// first so something is always affordable.
const ItemDef kItems[] = {
    //  id  name          kind                 price  hun hap hrt stack
    {  1, "Cheese",      ItemKind::Food,         5,   25,  0,  0,  9 },
    {  2, "Seeds",       ItemKind::Food,        10,   15,  5,  0,  9 },
    {  3, "Fruit",       ItemKind::Food,        20,   20, 15,  0,  9 },
    {  4, "Cake",        ItemKind::Food,        40,   30, 30,  0,  9 },
    {  5, "Bandage",     ItemKind::Health,      20,    0,  0,  1,  9 },
    {  6, "Medicine",    ItemKind::Health,      50,    0,  0,  2,  9 },
    {  7, "Tonic",       ItemKind::Health,      90,    0,  0,  5,  9 },
    {  8, "Ball",        ItemKind::Toy,         60,    0, 10,  0,  0 },
    {  9, "Wheel",       ItemKind::Toy,         90,    0,  5,  0,  0 },
    { 10, "Tunnel",      ItemKind::Toy,        120,    0, 10,  0,  0 },
    { 11, "Little hat",  ItemKind::Accessory,   80,    0,  5,  0,  0 },
    { 12, "Scarf",       ItemKind::Accessory,  100,    0,  5,  0,  0 },
    { 13, "Bow",         ItemKind::Accessory,  150,    0,  8,  0,  0 },
    { 14, "Meadow",      ItemKind::Scenery,    100,    0,  0,  0,  0 },
    { 15, "Night",       ItemKind::Scenery,    100,    0,  0,  0,  0 },
    { 16, "Rain",        ItemKind::Scenery,    100,    0,  0,  0,  0 },
    // Won rather than bought, but it has to live in the catalogue to be food:
    // slot 7 of the inventory was the one free byte there was. The machine draws
    // three different sweets and they all count as this, because three tracked
    // candies would mean a new save record.
    { 17, "Candy",       ItemKind::Food,        12,   15,  8,  0,  9 },
};

constexpr uint8_t kN = static_cast<uint8_t>(sizeof(kItems) / sizeof(kItems[0]));

}  // namespace

const ItemDef* catalogue() { return kItems; }
uint8_t catalogueSize() { return kN; }

const ItemDef* findItem(uint8_t id) {
  for (uint8_t i = 0; i < kN; ++i) {
    if (kItems[i].id == id) return &kItems[i];
  }
  return nullptr;
}

bool Wallet::owns(uint8_t id) const {
  if (id == 0 || id > 128) return false;
  const uint8_t idx = static_cast<uint8_t>(id - 1);
  return (owned[idx >> 6] >> (idx & 63)) & 1ULL;
}

void Wallet::markOwned(uint8_t id) {
  if (id == 0 || id > 128) return;
  const uint8_t idx = static_cast<uint8_t>(id - 1);
  owned[idx >> 6] |= (1ULL << (idx & 63));
}

uint8_t Wallet::count(uint8_t id) const {
  const int slot = inventorySlot(id);
  return slot < 0 ? 0 : inventory[slot];
}

void Wallet::addCount(uint8_t id, int8_t delta) {
  const int slot = inventorySlot(id);
  if (slot < 0) return;
  int v = static_cast<int>(inventory[slot]) + delta;
  if (v < 0) v = 0;
  if (v > 99) v = 99;
  inventory[slot] = static_cast<uint8_t>(v);
}

void Wallet::equip(uint8_t id) {
  const ItemDef* def = findItem(id);
  if (def == nullptr || !owns(id)) return;
  uint8_t slot = 0;
  if (def->kind == ItemKind::Accessory) {
    slot = 0;   // head/body share the accessory bank for now
  } else if (def->kind == ItemKind::Scenery) {
    slot = 2;
  } else {
    return;
  }
  equipped[slot] = id;
}

uint8_t Wallet::equippedAt(uint8_t slot) const {
  return slot < 3 ? equipped[slot] : 0;
}

int inventorySlot(uint8_t id) {
  const ItemDef* def = findItem(id);
  if (def == nullptr) return -1;
  if (def->kind == ItemKind::Food) {
    switch (id) {
      case 1: return 0;
      case 2: return 1;
      case 3: return 2;
      case 4: return 3;
      case 17: return 7;   // Candy. The only free slot in the saved inventory.
      default: return -1;
    }
  }
  if (def->kind == ItemKind::Health) {
    switch (id) {
      case 5: return 4;
      case 6: return 5;
      case 7: return 6;
      default: return -1;
    }
  }
  return -1;
}

bool tryBuy(const Wallet& current, uint8_t itemId, Wallet& out) {
  const ItemDef* def = findItem(itemId);
  if (def == nullptr) return false;
  if (current.coins < def->price) return false;

  out = current;

  if (def->maxStack == 0) {
    if (current.owns(itemId)) return false;   // durable, already theirs
    out.markOwned(itemId);
  } else {
    const int slot = inventorySlot(itemId);
    if (slot >= 0) {
      if (out.inventory[slot] >= def->maxStack) return false;
      out.inventory[slot] = static_cast<uint8_t>(out.inventory[slot] + 1);
    }
    out.markOwned(itemId);
  }

  out.coins = current.coins - def->price;
  return true;
}

bool consume(const Wallet& current, uint8_t itemId, Wallet& out) {
  const int slot = inventorySlot(itemId);
  if (slot < 0) return false;
  if (current.inventory[slot] == 0) return false;
  out = current;
  out.inventory[slot] = static_cast<uint8_t>(out.inventory[slot] - 1);
  return true;
}

uint32_t payoutForScore(uint32_t score, bool firstTimeToday) {
  // 1 coin per 10 points, not per 100. A good 30 s run of Cheese Rush scores
  // about 200 (10 a pickup), so per-100 paid 2 coins against food priced at
  // 5-40: the catalogue was unreachable and the 300/day cap would have needed
  // 30 000 points. Per-10 makes a good run worth ~20 and the priciest item
  // (150) about a week of normal play.
  uint32_t coins = score / 10u;
  if (coins == 0 && score > 0) coins = 1;    // a completed run always pays 1
  if (firstTimeToday) coins += coins / 2u;   // the +50% variety bonus
  return coins;
}

}  // namespace tama
