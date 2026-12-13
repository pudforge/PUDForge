#include "mods/ai_blocks.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace pfe::mods {

namespace {

bool isGoto(const AiBlock& b) { return b.ins.unknown == 0 && b.ins.opcode == PF_AI_OP_GOTO; }

// The same row, the byte a goto aims at aside (it moves with the rows; a goto is still that goto).
bool sameRow(const pf_ai_instruction& a, const pf_ai_instruction& b) {
    if (a.opcode != b.opcode || a.unknown != b.unknown || a.length != b.length) return false;
    if (a.unknown == 0 && a.opcode == PF_AI_OP_GOTO) return true;
    return a.target == b.target && a.value == b.value;
}

bool sameInstruction(const pf_ai_instruction& a, const pf_ai_instruction& b) {
    return a.opcode == b.opcode && a.unknown == b.unknown && a.length == b.length && a.target == b.target && a.value == b.value;
}

}  // namespace

AiBlock AiBlock::from(const pf_ai_instruction& ins) {
    AiBlock b;
    b.ins = ins;
    b.target = ins.target;
    b.value = ins.value;
    return b;
}

bool AiBlock::toInstruction(pf_ai_instruction& out, std::string& error) const {
    if (!decoded()) {
        out = ins;
        return true;
    }
    if (value < 0 || value > int64_t(0xFFFFFFFF)) return error = std::to_string(value) + " is too large for this instruction.", false;
    char why[256] = {};
    if (pf_ai_make_instruction(ins.opcode, target, uint32_t(value), &out, why, int(sizeof why)) != PF_OK)
        return error = why[0] ? why : std::to_string(value) + " is too large for this instruction.", false;
    return true;
}

void AiBlock::setAction(int action) {
    pf_ai_instruction made{};
    pf_ai_instruction now = ins;
    now.target = uint8_t(std::clamp(target, 0, 255));
    now.value = uint32_t(std::clamp<int64_t>(value, 0, 0xFFFFFFFF));
    pf_ai_with_action(&now, action, &made);
    *this = from(made);
}

void layoutBlocks(std::vector<AiBlock>& blocks, int start) {
    int at = start;
    for (AiBlock& b : blocks) {
        b.offset = at;
        at += b.length();
    }
}

std::vector<int> jumpAims(const std::vector<AiBlock>& blocks) {
    std::map<int, int> rowAt;
    for (size_t i = 0; i < blocks.size(); ++i) rowAt.emplace(blocks[i].offset, int(i));
    std::vector<int> out(blocks.size(), -1);
    for (size_t i = 0; i < blocks.size(); ++i) {
        if (!isGoto(blocks[i])) continue;
        const auto it = rowAt.find(int(blocks[i].value));
        if (it != rowAt.end()) out[i] = it->second;
    }
    return out;
}

void spliceKeepingJumps(std::vector<AiBlock>& blocks, int at, int remove, const std::vector<AiBlock>& insert, int start) {
    at = std::clamp(at, 0, int(blocks.size()));
    remove = std::clamp(remove, 0, int(blocks.size()) - at);
    // Each goto by its row and the row it aims at, as indices into the list after the splice.
    const std::vector<int> aims = jumpAims(blocks);
    auto moved = [&](int k) { return k < at ? k : k >= at + remove ? k - remove + int(insert.size()) : -1; };
    std::vector<std::pair<int, int>> keep;  // (goto row, aimed row), new indices
    for (size_t i = 0; i < blocks.size(); ++i)
        if (aims[i] >= 0) {
            const int g = moved(int(i)), t = moved(aims[i]);
            if (g >= 0 && t >= 0) keep.push_back({g, t});
        }
    blocks.erase(blocks.begin() + at, blocks.begin() + at + remove);
    blocks.insert(blocks.begin() + at, insert.begin(), insert.end());
    layoutBlocks(blocks, start);
    for (const auto& [g, t] : keep) {
        blocks[size_t(g)].value = blocks[size_t(t)].offset;
        blocks[size_t(g)].ins.value = uint32_t(blocks[size_t(t)].offset);
    }
}

std::vector<AiJumpTarget> scriptJumpTargets(const std::vector<AiBlock>& blocks) {
    std::map<int, std::string> named;
    if (!blocks.empty()) named[blocks[0].offset] = "Setup, byte " + std::to_string(blocks[0].offset);
    int wave = 0;
    for (size_t i = 0; i + 1 < blocks.size(); ++i) {
        const int a = blocks[i].action();
        if (a != PF_AI_LAUNCH_ATTACK) continue;
        // The wave after this one starts where the rows after the launch stop being its waits.
        size_t j = i + 1;
        while (j < blocks.size() && (blocks[j].action() == PF_AI_SLEEP || blocks[j].action() == PF_AI_WAIT)) ++j;
        if (j >= blocks.size()) break;
        ++wave;
        named.emplace(blocks[j].offset, "Wave " + std::to_string(wave + 1) + ", byte " + std::to_string(blocks[j].offset));
    }
    // The first wave starts after the setup's variables.
    for (size_t i = 0; i < blocks.size(); ++i) {
        if (blocks[i].action() == PF_AI_SET_VARIABLE) continue;
        if (i > 0) named.emplace(blocks[i].offset, "Wave 1, byte " + std::to_string(blocks[i].offset));
        break;
    }
    const std::vector<int> aims = jumpAims(blocks);
    for (int t : aims)
        if (t >= 0) named.emplace(blocks[size_t(t)].offset, "Row " + std::to_string(t + 1) + ", byte " + std::to_string(blocks[size_t(t)].offset));
    std::vector<AiJumpTarget> out;
    for (const auto& [offset, label] : named) out.push_back({offset, label});
    return out;
}

std::vector<AiJumpTarget> gotoChoices(uint32_t value, const std::vector<AiJumpTarget>& targets) {
    std::vector<AiJumpTarget> out = targets;
    if (std::none_of(out.begin(), out.end(), [&](const AiJumpTarget& t) { return uint32_t(t.offset) == value; })) {
        out.push_back({int(value), "Byte " + std::to_string(value)});
        std::sort(out.begin(), out.end(), [](const AiJumpTarget& a, const AiJumpTarget& b) { return a.offset < b.offset; });
    }
    return out;
}

int scriptCodeStart(const pf_ai_bin* bin, int script) {
    int sum = 0;
    const int n = pf_ai_bin_instruction_count(bin, script);
    for (int i = 0; i < n; ++i) {
        pf_ai_instruction ins{};
        if (pf_ai_bin_instruction(bin, script, i, &ins) == PF_OK) sum += ins.length;
    }
    return std::max(0, pf_ai_bin_script_code_length(bin, script) - sum);
}

std::vector<AiBlock> readScriptBlocks(const pf_ai_bin* bin, int script) {
    std::vector<AiBlock> out;
    if (!bin || !pf_ai_bin_has_script(bin, script) || pf_ai_bin_script_empty(bin, script)) return out;
    const int n = pf_ai_bin_instruction_count(bin, script);
    for (int i = 0; i < n; ++i) {
        pf_ai_instruction ins{};
        if (pf_ai_bin_instruction(bin, script, i, &ins) == PF_OK) out.push_back(AiBlock::from(ins));
    }
    layoutBlocks(out, pf_ai_bin_script_offset(bin, script) + scriptCodeStart(bin, script));
    return out;
}

bool writeScriptBlocks(pf_ai_bin* bin, int script, const std::vector<AiBlock>& before, const std::vector<AiBlock>& blocks, std::string& error) {
    std::vector<pf_ai_instruction> made(blocks.size());
    for (size_t i = 0; i < blocks.size(); ++i)
        if (!blocks[i].toInstruction(made[i], error)) return error = "Row " + std::to_string(i + 1) + ": " + error, false;
    // The rows that changed: what is between the rows that stayed at the start and at the end.
    size_t head = 0;
    while (head < before.size() && head < made.size() && sameRow(before[head].ins, made[head])) ++head;
    size_t tail = 0;
    while (tail < before.size() - head && tail < made.size() - head && sameRow(before[before.size() - 1 - tail].ins, made[made.size() - 1 - tail])) ++tail;
    const int at = int(head), remove = int(before.size() - head - tail), count = int(made.size() - head - tail);
    if (remove > 0 || count > 0) {
        for (int i = at; i < at + count; ++i)
            if (made[size_t(i)].unknown || pf_ai_action_of(&made[size_t(i)]) == PF_AI_OTHER)
                return error = "Row " + std::to_string(i + 1) + " is an instruction this program does not decode: it can stay where it is, not move.", false;
        if (pf_ai_bin_splice(bin, script, at, remove, made.data() + at, count) != PF_OK) return error = pf_ai_bin_last_error(bin), false;
    }
    // The gotos whose byte moved with their rows.
    for (size_t i = 0; i < made.size(); ++i) {
        pf_ai_instruction now{};
        if (pf_ai_bin_instruction(bin, script, int(i), &now) != PF_OK) return error = "The script did not take the change.", false;
        if (sameInstruction(now, made[i])) continue;
        if (pf_ai_bin_splice(bin, script, int(i), 1, &made[i], 1) != PF_OK) return error = pf_ai_bin_last_error(bin), false;
    }
    return true;
}

std::string compareRebuilt(const pf_ai_bin* before, const pf_ai_bin* after) {
    for (int s = 0; s < PF_AI_SLOTS; ++s) {
        const char* name = pf_ai_slot_name(s);
        const std::string who = name ? name : "Script " + std::to_string(s);
        const int a = pf_ai_bin_instruction_count(before, s), b = pf_ai_bin_instruction_count(after, s);
        if (a != b) return who + " had " + std::to_string(a) + " instructions and now has " + std::to_string(b) + ".";
        for (int i = 0; i < a; ++i) {
            pf_ai_instruction x{}, y{};
            pf_ai_bin_instruction(before, s, i, &x);
            pf_ai_bin_instruction(after, s, i, &y);
            if (sameInstruction(x, y)) continue;
            if (x.unknown == 0 && y.unknown == 0 && x.opcode == PF_AI_OP_GOTO && y.opcode == PF_AI_OP_GOTO) continue;
            return who + ": instruction " + std::to_string(i + 1) + " changed.";
        }
    }
    return {};
}

std::string aiString(int (*fn)(const pf_ai_bin*, int, char*, int), const pf_ai_bin* bin, int script) {
    const int need = fn(bin, script, nullptr, 0);
    if (need <= 0) return {};
    std::string buf(size_t(need) + 1, '\0');
    fn(bin, script, buf.data(), int(buf.size()));
    buf.resize(std::strlen(buf.c_str()));
    return buf;
}

std::string aiRowString(int (*fn)(const pf_ai_bin*, int, int, char*, int), const pf_ai_bin* bin, int script, int index) {
    const int need = fn(bin, script, index, nullptr, 0);
    if (need <= 0) return {};
    std::string buf(size_t(need) + 1, '\0');
    fn(bin, script, index, buf.data(), int(buf.size()));
    buf.resize(std::strlen(buf.c_str()));
    return buf;
}

}  // namespace pfe::mods
