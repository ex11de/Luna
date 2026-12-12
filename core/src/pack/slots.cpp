// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/pack/slots.hpp"

namespace lumen::pack {

namespace {

struct Tier {
  const char* file;   // part of the file name
  const char* label;
};

std::vector<Slot> buildCatalog() {
  std::vector<Slot> out;
  auto add = [&out](std::string id, std::string label, std::string group, std::string path, SlotKind kind) {
    out.push_back(Slot{std::move(id), std::move(label), std::move(group), std::move(path), kind});
  };

  static const Tier kToolTiers[] = {{"wood", "Wooden"}, {"stone", "Stone"}, {"iron", "Iron"},
                                    {"gold", "Golden"}, {"diamond", "Diamond"}, {"netherite", "Netherite"}};
  struct Tool {
    const char* id;
    const char* label;
    const char* group;
  };
  static const Tool kTools[] = {{"sword", "sword", "Swords"},       {"axe", "axe", "Axes"},
                                {"pickaxe", "pickaxe", "Pickaxes"}, {"shovel", "shovel", "Shovels"},
                                {"hoe", "hoe", "Hoes"}};
  for (const Tool& tool : kTools)
    for (const Tier& tier : kToolTiers)
      add(std::string(tool.id) + "_" + tier.file, std::string(tier.label) + " " + tool.label, tool.group,
          std::string("textures/items/") + tier.file + "_" + tool.id + ".png", SlotKind::Square);

  static const Tier kArmorTiers[] = {{"leather", "Leather"}, {"chainmail", "Chainmail"}, {"iron", "Iron"},
                                     {"gold", "Golden"},     {"diamond", "Diamond"},     {"netherite", "Netherite"}};
  static const char* const kPieces[] = {"helmet", "chestplate", "leggings", "boots"};
  for (const Tier& tier : kArmorTiers)
    for (const char* piece : kPieces)
      add(std::string("armor_") + tier.file + "_" + piece, std::string(tier.label) + " " + piece, "Armor items",
          std::string("textures/items/") + tier.file + "_" + piece + ".png", SlotKind::Square);

  static const Tier kModelTiers[] = {{"leather", "Leather"}, {"chain", "Chainmail"}, {"iron", "Iron"},
                                     {"gold", "Golden"},     {"diamond", "Diamond"},  {"netherite", "Netherite"}};
  for (const Tier& tier : kModelTiers) {
    add(std::string("armor_model_") + tier.file + "_1", std::string(tier.label) + " armor: helmet, chestplate, boots",
        "Armor on the player", std::string("textures/models/armor/") + tier.file + "_1.png", SlotKind::Armor);
    add(std::string("armor_model_") + tier.file + "_2", std::string(tier.label) + " armor: leggings",
        "Armor on the player", std::string("textures/models/armor/") + tier.file + "_2.png", SlotKind::Armor);
  }

  struct Plain {
    const char* id;
    const char* label;
    const char* file;
  };
  static const Plain kBlocks[] = {
      {"block_stone", "Stone", "stone"},           {"block_cobblestone", "Cobblestone", "cobblestone"},
      {"block_dirt", "Dirt", "dirt"},              {"block_planks_oak", "Oak planks", "planks_oak"},
      {"block_log_oak", "Oak log", "log_oak"},     {"block_sand", "Sand", "sand"},
      {"block_glass", "Glass", "glass"},           {"block_obsidian", "Obsidian", "obsidian"},
      {"block_bedrock", "Bedrock", "bedrock"},     {"block_grass_side", "Grass (side)", "grass_side"},
      {"block_diamond_ore", "Diamond ore", "diamond_ore"}, {"block_iron_ore", "Iron ore", "iron_ore"},
      {"block_gold_ore", "Gold ore", "gold_ore"},  {"block_coal_ore", "Coal ore", "coal_ore"},
      {"block_netherrack", "Netherrack", "netherrack"}, {"block_glowstone", "Glowstone", "glowstone"},
  };
  for (const Plain& b : kBlocks)
    add(b.id, b.label, "Blocks", std::string("textures/blocks/") + b.file + ".png", SlotKind::Square);

  static const Plain kItems[] = {
      {"item_apple", "Apple", "apple"},           {"item_golden_apple", "Golden apple", "apple_golden"},
      {"item_bow", "Bow", "bow_standby"},         {"item_arrow", "Arrow", "arrow"},
      {"item_stick", "Stick", "stick"},           {"item_diamond", "Diamond", "diamond"},
      {"item_ender_pearl", "Ender pearl", "ender_pearl"}, {"item_bread", "Bread", "bread"},
      {"item_fishing_rod", "Fishing rod", "fishing_rod_uncast"},
  };
  for (const Plain& it : kItems)
    add(it.id, it.label, "Other items", std::string("textures/items/") + it.file + ".png", SlotKind::Square);

  return out;
}

}  // namespace

const std::vector<Slot>& slotCatalog() {
  static const std::vector<Slot> catalog = buildCatalog();
  return catalog;
}

const Slot* findSlot(std::string_view id) {
  for (const Slot& s : slotCatalog())
    if (s.id == id) return &s;
  return nullptr;
}

bool dimensionsOk(SlotKind kind, std::uint32_t w, std::uint32_t h, std::string* why) {
  auto reject = [why](const char* text) {
    if (why) *why = text;
    return false;
  };
  switch (kind) {
    case SlotKind::Square:
      if (w != h) return reject("must be square (for example 16x16 or 32x32)");
      if (w < 8 || w > 1024) return reject("size must be from 8x8 to 1024x1024");
      return true;
    case SlotKind::Armor:
      if (w != 2 * h) return reject("armor textures must be twice as wide as tall (for example 64x32)");
      if (w < 64 || w > 2048) return reject("armor texture width must be from 64 to 2048");
      return true;
  }
  return false;
}

}  // namespace lumen::pack
