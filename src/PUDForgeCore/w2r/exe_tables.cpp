#include "exe_tables.hpp"

#include <cstdio>

namespace pf {
namespace w2r {
namespace {

uint32_t u16(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8); }
uint32_t u32(const uint8_t* p) { return u16(p) | (u16(p + 2) << 16); }

std::string hex8(uint32_t v) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "0x%08X", unsigned(v));
  return buf;
}

bool locate_objectives(const uint8_t* image, size_t size, size_t& offset, std::string& error) {
  if (!exe_file_offset(image, size, kObjectiveTable, offset, error)) return false;
  if (offset + kCampaignSlots * 2 > size) {
    error = "The objective table would run past the end of the file.";
    return false;
  }
  // Every id the shipped table holds is a small enum value or one of the two
  // flag values. Anything else means these are not the bytes we want.
  for (int i = 0; i < kCampaignSlots; i++) {
    const uint32_t value = u16(image + offset + size_t(i) * 2);
    if (value < 64 || value == kDestroyAllEnemies || value == kDeliverToCircle) continue;
    error = "The table does not look like objective ids (slot " + std::to_string(i) + " holds " +
            std::to_string(value) +
            "). This is probably not the executable these addresses were worked out from.";
    return false;
  }
  return true;
}

}  // namespace

bool exe_file_offset(const uint8_t* image, size_t size, uint32_t address, size_t& offset,
                     std::string& error) {
  offset = 0;
  if (!image || size < 0x40 || image[0] != 'M' || image[1] != 'Z') {
    error = "Not an executable.";
    return false;
  }
  const uint32_t pe = u32(image + 0x3C);
  if (pe == 0 || pe > size || size - pe < 24 + 2 || image[pe] != 'P' || image[pe + 1] != 'E' ||
      image[pe + 2] != 0 || image[pe + 3] != 0) {
    error = "Not a PE executable.";
    return false;
  }
  const uint32_t sections = u16(image + pe + 6);
  const uint32_t optional_size = u16(image + pe + 20);
  if (u16(image + pe + 24) != 0x10B) {
    error = "Only a 32-bit executable is understood, which is what the game ships.";
    return false;
  }
  if (size - pe < 56) {
    error = "Not a PE executable.";
    return false;
  }
  const uint32_t image_base = u32(image + pe + 52);
  if (address < image_base) {
    error = "Address " + hex8(address) + " is below the image base " + hex8(image_base) + ".";
    return false;
  }
  const uint32_t rva = address - image_base;
  const size_t table = size_t(pe) + 24 + optional_size;
  for (uint32_t i = 0; i < sections; i++) {
    const size_t at = table + size_t(i) * 40;
    if (at + 40 > size) break;
    const uint32_t virtual_size = u32(image + at + 8);
    const uint32_t virtual_address = u32(image + at + 12);
    const uint32_t raw_size = u32(image + at + 16);
    const uint32_t raw_offset = u32(image + at + 20);
    const uint32_t span = virtual_size > raw_size ? virtual_size : raw_size;
    if (rva < virtual_address || rva - virtual_address >= span) continue;
    const uint32_t within = rva - virtual_address;
    if (within >= raw_size) {
      error = "That address is in a section's uninitialised tail, which is not in the file.";
      return false;
    }
    offset = size_t(raw_offset) + within;
    return true;
  }
  error = "Address " + hex8(address) + " is not inside any section.";
  return false;
}

bool exe_objectives(const uint8_t* image, size_t size, std::vector<uint16_t>& out, std::string& error) {
  size_t offset = 0;
  if (!locate_objectives(image, size, offset, error)) return false;
  out.resize(kCampaignSlots);
  for (int i = 0; i < kCampaignSlots; i++) out[size_t(i)] = uint16_t(u16(image + offset + size_t(i) * 2));
  return true;
}

bool exe_set_objective(std::vector<uint8_t>& image, int slot, uint16_t id, std::string& error) {
  if (slot < 0 || slot >= kCampaignSlots) {
    error = "There are " + std::to_string(kCampaignSlots) + " campaign slots.";
    return false;
  }
  size_t offset = 0;
  if (!locate_objectives(image.data(), image.size(), offset, error)) return false;
  image[offset + size_t(slot) * 2] = uint8_t(id);
  image[offset + size_t(slot) * 2 + 1] = uint8_t(id >> 8);
  return true;
}

bool exe_thresholds(const uint8_t* image, size_t size, std::vector<uint16_t>& out, std::string& error) {
  size_t offset = 0;
  // The objective table is the evidence that this is the right executable;
  // the thresholds beside it have no shape of their own to check.
  if (!locate_objectives(image, size, offset, error)) return false;
  if (!exe_file_offset(image, size, kThresholdTable, offset, error)) return false;
  if (offset + kCampaignSlots * 2 > size) {
    error = "The threshold table would run past the end of the file.";
    return false;
  }
  out.resize(kCampaignSlots);
  for (int i = 0; i < kCampaignSlots; i++) out[size_t(i)] = uint16_t(u16(image + offset + size_t(i) * 2));
  return true;
}

bool exe_tech(const uint8_t* image, size_t size, TechTable table, std::vector<uint32_t>& out,
              std::string& error) {
  const uint32_t address = table == TechTable::kUnits      ? kTechUnitsTable
                           : table == TechTable::kUpgrades ? kTechUpgradesTable
                                                           : kTechSpellsTable;
  size_t offset = 0;
  if (!exe_file_offset(image, size, address, offset, error)) return false;
  if (offset + kCampaignSlots * 4 > size) {
    error = "The tech table runs past the end of the file.";
    return false;
  }
  out.resize(kCampaignSlots);
  for (int i = 0; i < kCampaignSlots; i++) out[size_t(i)] = u32(image + offset + size_t(i) * 4);
  return true;
}

void campaign_alow(uint32_t units, uint32_t upgrades, uint32_t spells, uint32_t openPlayers,
                   uint32_t out[kAlowArrayValues]) {
  const uint32_t masks[3] = {units, upgrades, spells};
  for (int block = 0; block < kAlowArrayBlocks; block++) {
    for (int p = 0; p < kAlowArrayPlayers; p++) out[block * kAlowArrayPlayers + p] = uint32_t(kAlowFanoutSeed[block]);
  }
  for (int t = 0; t < 3; t++) {
    const int block = kTechAlowBlock[t];
    for (int p = 0; p < kAlowArrayPlayers; p++) {
      const bool open = (openPlayers >> p) & 1u;
      out[block * kAlowArrayPlayers + p] = open ? kTechEverything : masks[t];
    }
  }
}

bool alow_opens_everything(const uint32_t arrays[kAlowArrayValues], uint32_t players) {
  if (!arrays || players == 0) return false;
  for (int p = 0; p < kAlowArrayPlayers; p++) {
    if (!((players >> p) & 1u)) continue;
    for (int t = 0; t < 3; t++) {
      if (arrays[kTechAlowBlock[t] * kAlowArrayPlayers + p] != kTechEverything) return false;
    }
  }
  return (players >> kAlowArrayPlayers) == 0;
}

}  // namespace w2r
}  // namespace pf
