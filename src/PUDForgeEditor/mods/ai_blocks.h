#pragma once

// The AI Scripts workspace's rows (docs/MOD_PROJECTS.md 3.6; RuneFoundry's AiBlock and its regrouping; StarDraft's
// AIS-20 to AIS-23): one row per instruction of a script in Rez/ai.bin, edited as an action, a subject and a value,
// and laid out again after every change so the jumps keep aiming at the rows they aimed at.
//
// The rules the tests hold (RuneFoundry's numbers): a row read and written back is the same instruction, so opening a
// script changes nothing (52); a value too large for its instruction is refused, never cut to fit (53); a goto holds
// an absolute byte, so inserting a row above the row it aims at moves the number with the row (102); and a goto that
// aims at no named place keeps its byte as an entry of its own, so showing it in a list does not aim it somewhere
// else (160).
//
// C++17: compiled into pf_tests as well as the editor library.

#include <cstdint>
#include <string>
#include <vector>

#include "pudforge/pudforge.h"

namespace pfe::mods {

inline constexpr const char* kAiBinPath = "Rez/ai.bin";

struct AiBlock {
    pf_ai_instruction ins{};  // as stored; an instruction the program does not decode is kept byte for byte
    int offset = 0;           // its byte in the file, once laid out
    // What the row is edited to. The value may be out of range while it is typed; toInstruction refuses it then.
    int target = 0;
    int64_t value = 0;

    static AiBlock from(const pf_ai_instruction& ins);
    int action() const { return pf_ai_action_of(&ins); }
    bool decoded() const { return ins.unknown == 0 && action() != PF_AI_OTHER; }
    int length() const { return ins.length; }
    // The instruction the row now says. False with `error` (English) for a value the instruction cannot hold.
    bool toInstruction(pf_ai_instruction& out, std::string& error) const;
    // The row as another action, with that action's starting values (a goto keeps where it aimed).
    void setAction(int action);
};

// Each row at the byte the row before it ends, from `start`.
void layoutBlocks(std::vector<AiBlock>& blocks, int start);
// For each row, the index of the row its goto aims at; -1 for a row that is no goto or aims outside the list.
std::vector<int> jumpAims(const std::vector<AiBlock>& blocks);
// Replaces `remove` rows at `at` with `insert`, lays the rows out from `start`, and points every goto that aimed at a
// row that is still there at that row's new byte. A goto that aimed at a removed row keeps its number.
void spliceKeepingJumps(std::vector<AiBlock>& blocks, int at, int remove, const std::vector<AiBlock>& insert, int start);

// The places a goto can be pointed at: a label and a byte.
struct AiJumpTarget {
    int offset = 0;
    std::string label;  // English: "Setup, byte 4", "Wave 2, byte 96"
};
// The named places of a script: its first row (the setup), the row after each attack is launched (a wave), and every
// row some goto aims at. In byte order.
std::vector<AiJumpTarget> scriptJumpTargets(const std::vector<AiBlock>& blocks);
// What a goto's list offers: the named places, and its own byte as an entry of its own when it is none of them.
std::vector<AiJumpTarget> gotoChoices(uint32_t value, const std::vector<AiJumpTarget>& targets);

// A script's rows, laid out where they are in the file.
std::vector<AiBlock> readScriptBlocks(const pf_ai_bin* bin, int script);
// The script's code starts this many bytes after its offset (the two header words).
int scriptCodeStart(const pf_ai_bin* bin, int script);

// Writes `blocks` (which were `before`, as read) back into the script: the splice of the rows that changed, and every
// goto whose byte moved. Undecoded rows can only be kept, so a change that would move one is refused. False with
// `error` when a row's value cannot be written.
bool writeScriptBlocks(pf_ai_bin* bin, int script, const std::vector<AiBlock>& before, const std::vector<AiBlock>& blocks, std::string& error);

// What differs between a file and its rebuild, instruction by instruction (a goto may move: it points at a byte, and
// the bytes moved). Empty: they say the same. RuneFoundry's check before Make room offers its result.
std::string compareRebuilt(const pf_ai_bin* before, const pf_ai_bin* after);

// A string out of the core's "full length returned" convention.
std::string aiString(int (*fn)(const pf_ai_bin*, int, char*, int), const pf_ai_bin* bin, int script);
std::string aiRowString(int (*fn)(const pf_ai_bin*, int, int, char*, int), const pf_ai_bin* bin, int script, int index);

}  // namespace pfe::mods
