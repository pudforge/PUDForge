// Which ALOW block each of the executable's campaign tech tables lands in, and
// what the game seeds the other blocks with: the layout every ALOW a mod writes
// follows (a shipped map's open section, a mission freed for its human).
//
// RuneFoundry and PUDForge disagreed. RuneFoundry's CampaignTech numbered the
// six blocks unit state, units, upgrade state, upgrades, spell state, spells,
// and called the table at 0x008C1C88 upgrades and 0x008C1D58 spells; PUDForge's
// kAlowBlockNames are the PUD format's own order, units allowed, spells start
// with, spells allowed, spells researching, upgrades allowed, upgrades
// researching. Settled from build 1.0.2.2818 (the one hash in w2r_addresses.cpp),
// by reading the code, in favour of the format's order:
//
// 1. The ALOW handler at 0x004D19D0 demands 0x180 bytes and copies 0x40 bytes
//    into 0x919210, 0x919250, 0x919290, 0x9192D0, 0x919310, 0x919350, in that
//    order: block n is the array at 0x919210 + 0x40 * n. Both sides agreed here.
//
// 2. The fanout at 0x004D2B40, which seeds the arrays before any chunk is read,
//    decrements its index before the stores:
//
//        004d2b4a  xor  eax, eax
//        004d2b60  sub  eax, 4                    ; -4 ... -0x40
//        004d2b6c  mov  ecx, [edi*4 + 0x8c1d58]
//        004d2b73  mov  edx, [edi*4 + 0x8c1c88]
//        004d2b7a  mov  esi, [edi*4 + 0x8c1ae8]
//        004d2b8c  mov  [eax + 0x919250], esi     ; 0x919210.. block 0
//        004d2b92  mov  [eax + 0x9192d0], edx     ; 0x919290.. block 2
//        004d2b98  mov  [eax + 0x919350], ecx     ; 0x919310.. block 4
//        004d2b9e  mov  [eax + 0x919290], 0x4020  ; 0x919250.. block 1
//        004d2ba8  mov  [eax + 0x919310], 0       ; 0x9192d0.. block 3
//        004d2bb2  mov  [eax + 0x919390], 0       ; 0x919350.. block 5
//        004d2bbc  cmp  eax, -0x40
//
//    so every store lands one array below the address it names. RuneFoundry's
//    notes read the displacements as the arrays, which put the units table in
//    block 1 and left block 0 "not yet identified".
//
// 3. What reads block 0 is the unit bits: the command card tests
//    [0x919210 + 4p] against 0x10000000 (Castle), 0x08000000 (Keep), 0x20000
//    (Barracks) and 0x10 (Archer) at 0x004E3733 to 0x004E3AE1 — the bit names
//    of alow_upgrade_bits.cpp's unit table. And block 1 is the spells known: the
//    research handler at 0x004ACC41 and 0x004ACC6D ORs bits 0 and 10, the two
//    vision spells alow_defaults.cpp says arrive with an upgrade, into
//    [0x919250 + 4p].
//
// 4. The two tables RuneFoundry named are the other way round. 0x008C1D58 holds
//    0x143 for Human 4 (bits 0, 1, 6, 8: Arrow 1 and 2, Ship Cannon 1, Ship
//    Armor 1 — the first naval mission) and, over the 28 Tides of Darkness
//    slots, never sets bits 10, 11, 14 or 15, the four upgrade bits the game
//    leaves unused (the expansion's slots open 0x3FFF whole); and its bits are
//    shared by both races where 0x008C1C88's split into Human ones (0-9) and Orc
//    ones (10-15), as the spell names do. 0x008C1C88 is zero for the
//    first seven missions of each side, then gives Human 8 Holy Vision and
//    Healing (0x100003) and Orc 9 Eye of Kilrogg and Bloodlust (0x100C00), as
//    the church and the altar arrive. (Both also set bit 20, which the spell
//    names leave unnamed and the upgrade names call Paladins / Ogre-Mages: the
//    campaign grants that research through the spell block.) So 0x008C1D58 is
//    upgrades (block 4) and 0x008C1C88 spells (block 2), and the seeds are
//    the corpus's: 0x4020 in spellsStartWith (17 of the 40 corpus maps with the
//    section), zero in both researching blocks (39 of 40).
//
// What following RuneFoundry would have done: its open section {0, all, 0x4020,
// all, 0, all} lets nobody build anything, starts every player knowing every
// spell, and leaves every upgrade researching. A mission freed its way keeps
// its human locked out of everything but the campaign's spells.

#include "../w2r/exe_tables.hpp"

namespace pf {
namespace w2r {

// Units 0x008C1AE8, upgrades 0x008C1D58, spells 0x008C1C88 (TechTable order).
const int kTechAlowBlock[3] = {0, 4, 2};

// Per block, the value the fanout seeds for every player: a table's block has
// none of its own (-1), the mission's mask goes there.
const int64_t kAlowFanoutSeed[kAlowArrayBlocks] = {
    -1,          // unitsAllowed: the units table
    0x00004020,  // spellsStartWith: the two attack spells (bits 5 and 14)
    -1,          // spellsAllowed: the spells table
    0,           // spellsResearching
    -1,          // upgradesAllowed: the upgrades table
    0,           // upgradesResearching
};

}  // namespace w2r
}  // namespace pf
