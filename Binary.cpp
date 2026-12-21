#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <string>
#include <algorithm>

struct Instruction {
    size_t offset;
    size_t length;
    std::string text;
    bool hasTarget;
    size_t targetOffset;
    bool isShortJump;
    std::string mnemonic;
};

static const char* reg16Name(uint8_t r) {
    static const char* names[8] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
    return names[r & 7];
}

static const char* reg32Name(uint8_t r) {
    static const char* names[8] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
    return names[r & 7];
}

static const char* reg64Name(uint8_t r) {
    static const char* names[16] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"
    };
    return names[r & 15];
}
static const char* reg8Name(uint8_t r, bool hasRex) {
    if (!hasRex) {
        static const char* names[8] = {"al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"};
        return names[r & 7];
    }
    static const char* namesRex[16] = {
        "al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
        "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"
    };
    return namesRex[r & 15];
}

static const char* sregName(uint8_t r) {
    if (r >= 6) return "";
    static const char* names[6] = {"es", "cs", "ss", "ds", "fs", "gs"};
    return names[r];
}

static const char* jccName(uint8_t cc) {
    static const char* names[16] = {
        "jo", "jno", "jb", "jae", "je", "jne", "jbe", "ja",
        "js", "jns", "jp", "jnp", "jl", "jge", "jle", "jg"
    };
    return names[cc & 15];
}

static const char* aluGroupName(uint8_t regField) {
    static const char* names[8] = {"add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"};
    return names[regField & 7];
}
static uint16_t readU16(const std::vector<uint8_t>& buf, size_t pos) {
    if (pos + 2 > buf.size()) return 0;
    return static_cast<uint16_t>(buf[pos]) | (static_cast<uint16_t>(buf[pos + 1]) << 8);
}

static uint32_t readU32(const std::vector<uint8_t>& buf, size_t pos) {
    if (pos + 4 > buf.size()) return 0;
    return static_cast<uint32_t>(buf[pos]) |
           (static_cast<uint32_t>(buf[pos + 1]) << 8) |
           (static_cast<uint32_t>(buf[pos + 2]) << 16) |
           (static_cast<uint32_t>(buf[pos + 3]) << 24);
}

static uint64_t readU64(const std::vector<uint8_t>& buf, size_t pos) {
    if (pos + 8 > buf.size()) return 0;
    return static_cast<uint64_t>(readU32(buf, pos)) |
           (static_cast<uint64_t>(readU32(buf, pos + 4)) << 32);
}

static std::string formatHex(uint64_t val) {
    char tmp[32];
    uint32_t hi = static_cast<uint32_t>(val >> 32);
    uint32_t lo = static_cast<uint32_t>(val & 0xFFFFFFFFULL);
    if (hi != 0) {
        std::snprintf(tmp, sizeof(tmp), "0x%X%08X", static_cast<unsigned int>(hi), static_cast<unsigned int>(lo));
    } else {
        std::snprintf(tmp, sizeof(tmp), "0x%X", static_cast<unsigned int>(lo));
    }
    return std::string(tmp);
}

static std::string formatSignedHex8(int8_t val) {
    if (val < 0) {
        return "-" + formatHex(static_cast<uint8_t>(-val));
    }
    return formatHex(static_cast<uint8_t>(val));
}

static std::string formatBytesDb(const std::vector<uint8_t>& buf, size_t start, size_t count) {
    std::string out = "db ";
    for (size_t i = 0; i < count && (start + i) < buf.size(); ++i) {
        if (i > 0) out += ", ";
        char tmp[16];
        std::snprintf(tmp, sizeof(tmp), "0x%02X", buf[start + i]);
        out += tmp;
    }
    return out;
}

static const char* sizeKeyword(int opSize) {
    if (opSize == 8) return "byte";
    if (opSize == 16) return "word";
    if (opSize == 64) return "qword";
    return "dword";
}

static const char* getSizedReg(uint8_t idx, int opSize, int bits) {
    if (opSize == 8) return reg8Name(idx, bits == 64);
    if (opSize == 16) return reg16Name(idx);
    if (opSize == 64) return reg64Name(idx);
    return reg32Name(idx);
}
static std::string parseRM16(const std::vector<uint8_t>& buf, size_t& pos, uint8_t modrm, int opSize, bool withSizePrefix) {
    uint8_t mod = (modrm >> 6) & 3;
    uint8_t rm = modrm & 7;
    if (mod == 3) {
        return (opSize == 8) ? reg8Name(rm, false) : reg16Name(rm);
    }
    static const char* base16[8] = {
        "bx+si", "bx+di", "bp+si", "bp+di", "si", "di", "bp", "bx"
    };
    std::string mem;
    if (mod == 0 && rm == 6) {
        if (pos + 2 > buf.size()) return "";
        uint16_t disp = readU16(buf, pos);
        pos += 2;
        mem = "[" + formatHex(disp) + "]";
    } else {
        mem = "[" + std::string(base16[rm]);
        if (mod == 1) {
            if (pos + 1 > buf.size()) return "";
            int8_t disp = static_cast<int8_t>(buf[pos++]);
            if (disp == 0) return "";
            if (disp > 0) mem += "+" + formatHex(static_cast<uint8_t>(disp));
            else mem += "-" + formatHex(static_cast<uint8_t>(-disp));
        } else if (mod == 2) {
            if (pos + 2 > buf.size()) return "";
            int16_t sdisp = static_cast<int16_t>(readU16(buf, pos));
            uint16_t disp = readU16(buf, pos);
            pos += 2;
            if (sdisp >= -128 && sdisp <= 127) return "";
            mem += "+" + formatHex(disp);
        }
        mem += "]";
    }
    if (withSizePrefix) return std::string(sizeKeyword(opSize)) + " " + mem;
    return mem;
}

static std::string parseRM3264(const std::vector<uint8_t>& buf, size_t& pos, uint8_t modrm, int bits, int opSize, bool rexB, bool rexX, bool withSizePrefix) {
    uint8_t mod = (modrm >> 6) & 3;
    uint8_t rm = (modrm & 7) | (rexB ? 8 : 0);
    if (mod == 3) {
        return getSizedReg(rm, opSize, bits);
    }
    uint8_t rmLow = modrm & 7;
    std::string mem = "[";
    bool hasSib = (rmLow == 4);
    uint8_t sib = 0;
    if (hasSib) {
        if (pos + 1 > buf.size()) return "";
        sib = buf[pos++];
    }
    if (!hasSib) {
        if (mod == 0 && rmLow == 5) {
            if (pos + 4 > buf.size()) return "";
            uint32_t disp = readU32(buf, pos);
            pos += 4;
            if (bits == 64) mem += "rel " + formatHex(disp);
            else mem += formatHex(disp);
        } else {
            mem += (bits == 64) ? reg64Name(rm) : reg32Name(rm);
        }
    } else {
        uint8_t scale = 1 << ((sib >> 6) & 3);
        uint8_t index = ((sib >> 3) & 7) | (rexX ? 8 : 0);
        uint8_t base = (sib & 7) | (rexB ? 8 : 0);
        bool hasBase = !(mod == 0 && (sib & 7) == 5);
        if (hasBase) {
            mem += (bits == 64) ? reg64Name(base) : reg32Name(base);
        }
        if ((sib & 7) != 4 || rexX) {
            if (hasBase) mem += "+";
            mem += (bits == 64) ? reg64Name(index) : reg32Name(index);
            if (scale > 1) {
                char sc[8];
                std::snprintf(sc, sizeof(sc), "*%u", scale);
                mem += sc;
            }
        }
        if (!hasBase) {
            if (pos + 4 > buf.size()) return "";
            uint32_t disp = readU32(buf, pos);
            pos += 4;
            if (hasBase || ((sib & 7) != 4 || rexX)) mem += "+";
            mem += formatHex(disp);
        }
    }
    if (mod == 1) {
        if (pos + 1 > buf.size()) return "";
        int8_t disp = static_cast<int8_t>(buf[pos++]);
        if (disp == 0) return "";
        if (disp > 0) mem += "+" + formatHex(static_cast<uint8_t>(disp));
        else mem += "-" + formatHex(static_cast<uint8_t>(-disp));
    } else if (mod == 2) {
        if (pos + 4 > buf.size()) return "";
        int32_t sdisp = static_cast<int32_t>(readU32(buf, pos));
        uint32_t disp = readU32(buf, pos);
        pos += 4;
        if (sdisp >= -128 && sdisp <= 127) return "";
        mem += "+" + formatHex(disp);
    }
    mem += "]";
    if (withSizePrefix) return std::string(sizeKeyword(opSize)) + " " + mem;
    return mem;
}
static const char* makeRegName(uint8_t r, int sz, bool hasRex) {
    if (sz == 8) return reg8Name(r, hasRex);
    if (sz == 16) return reg16Name(r);
    if (sz == 64) return reg64Name(r);
    return reg32Name(r);
}

static Instruction makeFallbackByte(const std::vector<uint8_t>& buf, size_t offset) {
    Instruction ins;
    ins.offset = offset;
    ins.length = 1;
    ins.hasTarget = false;
    ins.targetOffset = 0;
    ins.isShortJump = false;
    ins.text = formatBytesDb(buf, offset, 1);
    return ins;
}

static Instruction decodeOne(const std::vector<uint8_t>& buf, size_t offset, int defaultBits, size_t maxCodeEnd) {
    Instruction ins;
    ins.offset = offset;
    ins.hasTarget = false;
    ins.targetOffset = 0;
    ins.isShortJump = false;

    size_t pos = offset;
    bool prefix66 = false;
    bool prefix67 = false;
    bool rexW = false;
    bool rexR = false;
    bool rexX = false;
    bool rexB = false;
    bool hasRex = false;
    int prefixCount = 0;

    while (pos < maxCodeEnd && prefixCount < 4) {
        uint8_t b = buf[pos];
        if (b == 0x66 && defaultBits != 16) {
            if (prefix66) return makeFallbackByte(buf, offset);
            prefix66 = true;
            pos++;
            prefixCount++;
        } else if (b == 0x67) {
            if (prefix67) return makeFallbackByte(buf, offset);
            prefix67 = true;
            pos++;
            prefixCount++;
        } else if (defaultBits == 64 && (b >= 0x40 && b <= 0x4F)) {
            if (hasRex) return makeFallbackByte(buf, offset);
            hasRex = true;
            rexW = (b & 8) != 0;
            rexR = (b & 4) != 0;
            rexX = (b & 2) != 0;
            rexB = (b & 1) != 0;
            pos++;
            prefixCount++;
        } else {
            break;
        }
    }

    if (pos >= maxCodeEnd) return makeFallbackByte(buf, offset);

    int opSize = defaultBits;
    if (defaultBits == 16) opSize = prefix66 ? 32 : 16;
    else if (defaultBits == 32) opSize = prefix66 ? 16 : 32;
    else if (defaultBits == 64) {
        if (rexW) opSize = 64;
        else if (prefix66) opSize = 16;
        else opSize = 32;
    }

    bool noPrefix = (!prefix66 && !prefix67 && !hasRex);
    uint8_t op = buf[pos++];

    if (noPrefix) {
        if (op == 0x90) { ins.length = pos - offset; ins.text = "nop"; return ins; }
        if (op == 0xC3) { ins.length = pos - offset; ins.text = "ret"; return ins; }
        if (op == 0xCB) { ins.length = pos - offset; ins.text = "retf"; return ins; }
        if (op == 0xC2 && pos + 2 <= maxCodeEnd) {
            uint16_t imm = readU16(buf, pos);
            pos += 2;
            ins.length = pos - offset;
            ins.text = "ret " + formatHex(imm);
            return ins;
        }
        if (op == 0xCF) {
            ins.length = pos - offset;
            ins.text = (defaultBits == 64) ? "iretq" : ((defaultBits == 32) ? "iretd" : "iret");
            return ins;
        }
        if (op == 0xF4) { ins.length = pos - offset; ins.text = "hlt"; return ins; }
        if (op == 0xFA) { ins.length = pos - offset; ins.text = "cli"; return ins; }
        if (op == 0xFB) { ins.length = pos - offset; ins.text = "sti"; return ins; }
        if (op == 0xFC) { ins.length = pos - offset; ins.text = "cld"; return ins; }
        if (op == 0xFD) { ins.length = pos - offset; ins.text = "std"; return ins; }
        if (op == 0xAC) { ins.length = pos - offset; ins.text = "lodsb"; return ins; }
        if (op == 0xAA) { ins.length = pos - offset; ins.text = "stosb"; return ins; }
        if (op == 0xA4) { ins.length = pos - offset; ins.text = "movsb"; return ins; }
        if (op == 0xAE) { ins.length = pos - offset; ins.text = "scasb"; return ins; }
        if (op == 0xA6) { ins.length = pos - offset; ins.text = "cmpsb"; return ins; }
        if (op == 0xCD && pos < maxCodeEnd) {
            uint8_t vec = buf[pos++];
            ins.length = pos - offset;
            ins.text = "int " + formatHex(vec);
            return ins;
        }
        if (op == 0x6A && pos < maxCodeEnd) {
            int8_t imm = static_cast<int8_t>(buf[pos++]);
            ins.length = pos - offset;
            ins.text = "push strict byte " + formatSignedHex8(imm);
            return ins;
        }
    }
    if (!prefix67 && !hasRex && op == 0x68) {
        size_t immBytes = (opSize == 16) ? 2 : 4;
        if (pos + immBytes <= maxCodeEnd) {
            uint32_t imm = (immBytes == 2) ? readU16(buf, pos) : readU32(buf, pos);
            pos += immBytes;
            ins.length = pos - offset;
            ins.text = std::string("push strict ") + ((immBytes == 2) ? "word " : "dword ") + formatHex(imm);
            return ins;
        }
    }

    if (!prefix67 && op >= 0x50 && op <= 0x57) {
        if (defaultBits == 64 && rexW) return makeFallbackByte(buf, offset);
        uint8_t r = (op - 0x50) | (rexB ? 8 : 0);
        int sz = (defaultBits == 64) ? (prefix66 ? 16 : 64) : opSize;
        ins.length = pos - offset;
        ins.text = std::string("push ") + makeRegName(r, sz, hasRex);
        return ins;
    }

    if (!prefix67 && op >= 0x58 && op <= 0x5F) {
        if (defaultBits == 64 && rexW) return makeFallbackByte(buf, offset);
        uint8_t r = (op - 0x58) | (rexB ? 8 : 0);
        int sz = (defaultBits == 64) ? (prefix66 ? 16 : 64) : opSize;
        ins.length = pos - offset;
        ins.text = std::string("pop ") + makeRegName(r, sz, hasRex);
        return ins;
    }

    if (defaultBits != 64 && noPrefix) {
        if (op == 0x06) { ins.length = pos - offset; ins.text = "push es"; return ins; }
        if (op == 0x07) { ins.length = pos - offset; ins.text = "pop es"; return ins; }
        if (op == 0x0E) { ins.length = pos - offset; ins.text = "push cs"; return ins; }
        if (op == 0x16) { ins.length = pos - offset; ins.text = "push ss"; return ins; }
        if (op == 0x17) { ins.length = pos - offset; ins.text = "pop ss"; return ins; }
        if (op == 0x1E) { ins.length = pos - offset; ins.text = "push ds"; return ins; }
        if (op == 0x1F) { ins.length = pos - offset; ins.text = "pop ds"; return ins; }
    }

    if (defaultBits != 64 && !prefix67) {
        if (op >= 0x40 && op <= 0x47) {
            ins.length = pos - offset;
            ins.text = std::string("inc ") + makeRegName(op - 0x40, opSize, false);
            return ins;
        }
        if (op >= 0x48 && op <= 0x4F) {
            ins.length = pos - offset;
            ins.text = std::string("dec ") + makeRegName(op - 0x48, opSize, false);
            return ins;
        }
    }

    if (!prefix66 && !prefix67 && op >= 0xB0 && op <= 0xB7 && pos < maxCodeEnd) {
        if (rexW || rexR || rexX) return makeFallbackByte(buf, offset);
        uint8_t r = (op - 0xB0) | (rexB ? 8 : 0);
        uint8_t imm = buf[pos++];
        ins.length = pos - offset;
        ins.text = std::string("mov ") + makeRegName(r, 8, hasRex) + ", " + formatHex(imm);
        return ins;
    }

    if (!prefix67 && op >= 0xB8 && op <= 0xBF) {
        if (rexR || rexX) return makeFallbackByte(buf, offset);
        uint8_t r = (op - 0xB8) | (rexB ? 8 : 0);
        size_t immBytes = static_cast<size_t>(opSize / 8);
        if (pos + immBytes <= maxCodeEnd) {
            uint64_t imm = 0;
            if (immBytes == 2) imm = readU16(buf, pos);
            else if (immBytes == 4) imm = readU32(buf, pos);
            else if (immBytes == 8) imm = readU64(buf, pos);
            pos += immBytes;
            ins.length = pos - offset;
            ins.text = std::string("mov ") + makeRegName(r, opSize, hasRex) + ", strict " + std::string(sizeKeyword(opSize)) + " " + formatHex(imm);
            return ins;
        }
    }

    if ((op == 0x80 || op == 0x81 || op == 0x83) && pos < maxCodeEnd) {
        if (op == 0x80 && (prefix66 || rexW)) return makeFallbackByte(buf, offset);
        if (prefix67) return makeFallbackByte(buf, offset);
        uint8_t modrm = buf[pos++];
        if (rexR) return makeFallbackByte(buf, offset);
        uint8_t regOp = (modrm >> 3) & 7;
        int sz = (op == 0x80) ? 8 : opSize;
        std::string dst = (defaultBits == 16)
            ? parseRM16(buf, pos, modrm, sz, true)
            : parseRM3264(buf, pos, modrm, defaultBits, sz, rexB, rexX, true);
        if (!dst.empty()) {
            if (op == 0x80 || op == 0x83) {
                if (pos < maxCodeEnd) {
                    uint8_t imm8 = buf[pos++];
                    ins.length = pos - offset;
                    if (op == 0x83) {
                        ins.text = std::string(aluGroupName(regOp)) + " " + dst + ", strict byte " + formatSignedHex8(static_cast<int8_t>(imm8));
                    } else {
                        ins.text = std::string(aluGroupName(regOp)) + " " + dst + ", " + formatHex(imm8);
                    }
                    return ins;
                }
            } else {
                size_t immBytes = (opSize == 16) ? 2 : 4;
                if (pos + immBytes <= maxCodeEnd) {
                    uint32_t imm = (immBytes == 2) ? readU16(buf, pos) : readU32(buf, pos);
                    pos += immBytes;
                    ins.length = pos - offset;
                    ins.text = std::string(aluGroupName(regOp)) + " " + dst + ", strict " + std::string(sizeKeyword(immBytes * 8)) + " " + formatHex(imm);
                    return ins;
                }
            }
        }
    }
    if ((op == 0x69 || op == 0x6B) && pos < maxCodeEnd && !prefix67) {
        uint8_t modrm = buf[pos++];
        uint8_t regIdx = ((modrm >> 3) & 7) | (rexR ? 8 : 0);
        std::string src = (defaultBits == 16)
            ? parseRM16(buf, pos, modrm, opSize, true)
            : parseRM3264(buf, pos, modrm, defaultBits, opSize, rexB, rexX, true);
        if (!src.empty()) {
            if (op == 0x6B && pos < maxCodeEnd) {
                int8_t imm8 = static_cast<int8_t>(buf[pos++]);
                ins.length = pos - offset;
                ins.text = std::string("imul ") + makeRegName(regIdx, opSize, hasRex) + ", " + src + ", " + formatSignedHex8(imm8);
                return ins;
            } else if (op == 0x69) {
                size_t immBytes = (opSize == 16) ? 2 : 4;
                if (pos + immBytes <= maxCodeEnd) {
                    uint32_t imm = (immBytes == 2) ? readU16(buf, pos) : readU32(buf, pos);
                    pos += immBytes;
                    ins.length = pos - offset;
                    ins.text = std::string("imul ") + makeRegName(regIdx, opSize, hasRex) + ", " + src + ", " + formatHex(imm);
                    return ins;
                }
            }
        }
    }

    if (noPrefix && op == 0xEB && pos < maxCodeEnd) {
        int8_t rel = static_cast<int8_t>(buf[pos++]);
        intptr_t target = static_cast<intptr_t>(pos) + rel;
        if (target >= 0 && static_cast<size_t>(target) <= maxCodeEnd) {
            ins.length = pos - offset;
            ins.hasTarget = true;
            ins.isShortJump = true;
            ins.mnemonic = "jmp short";
            ins.targetOffset = static_cast<size_t>(target);
            return ins;
        }
    }

    if (noPrefix && op >= 0x70 && op <= 0x7F && pos < maxCodeEnd) {
        int8_t rel = static_cast<int8_t>(buf[pos++]);
        intptr_t target = static_cast<intptr_t>(pos) + rel;
        if (target >= 0 && static_cast<size_t>(target) <= maxCodeEnd) {
            ins.length = pos - offset;
            ins.hasTarget = true;
            ins.isShortJump = true;
            ins.mnemonic = std::string(jccName(op - 0x70)) + " short";
            ins.targetOffset = static_cast<size_t>(target);
            return ins;
        }
    }

    if (noPrefix && op == 0xE2 && pos < maxCodeEnd) {
        int8_t rel = static_cast<int8_t>(buf[pos++]);
        intptr_t target = static_cast<intptr_t>(pos) + rel;
        if (target >= 0 && static_cast<size_t>(target) <= maxCodeEnd) {
            ins.length = pos - offset;
            ins.hasTarget = true;
            ins.isShortJump = true;
            ins.mnemonic = "loop";
            ins.targetOffset = static_cast<size_t>(target);
            return ins;
        }
    }

    if (noPrefix && (op == 0xE8 || op == 0xE9)) {
        size_t relBytes = (defaultBits == 16) ? 2 : 4;
        if (pos + relBytes <= maxCodeEnd) {
            intptr_t rel = (relBytes == 2)
                ? static_cast<int16_t>(readU16(buf, pos))
                : static_cast<int32_t>(readU32(buf, pos));
            pos += relBytes;
            intptr_t target = static_cast<intptr_t>(pos) + rel;
            if (target >= 0 && static_cast<size_t>(target) <= maxCodeEnd) {
                ins.length = pos - offset;
                ins.hasTarget = true;
                ins.isShortJump = false;
                ins.mnemonic = (op == 0xE8) ? "call" : "jmp near";
                ins.targetOffset = static_cast<size_t>(target);
                return ins;
            }
        }
    }

    if (noPrefix && op == 0x0F && pos < maxCodeEnd) {
        uint8_t op2 = buf[pos++];
        if (op2 >= 0x80 && op2 <= 0x8F) {
            size_t relBytes = (defaultBits == 16) ? 2 : 4;
            if (pos + relBytes <= maxCodeEnd) {
                intptr_t rel = (relBytes == 2)
                    ? static_cast<int16_t>(readU16(buf, pos))
                    : static_cast<int32_t>(readU32(buf, pos));
                pos += relBytes;
                intptr_t target = static_cast<intptr_t>(pos) + rel;
                if (target >= 0 && static_cast<size_t>(target) <= maxCodeEnd) {
                    ins.length = pos - offset;
                    ins.hasTarget = true;
                    ins.isShortJump = false;
                    ins.mnemonic = std::string(jccName(op2 - 0x80)) + " near";
                    ins.targetOffset = static_cast<size_t>(target);
                    return ins;
                }
            }
        }
    }

    if (op == 0x8D && pos < maxCodeEnd && !prefix67) {
        uint8_t modrm = buf[pos++];
        uint8_t regIdx = ((modrm >> 3) & 7) | (rexR ? 8 : 0);
        std::string src = (defaultBits == 16)
            ? parseRM16(buf, pos, modrm, opSize, false)
            : parseRM3264(buf, pos, modrm, defaultBits, opSize, rexB, rexX, false);
        if (!src.empty() && ((modrm >> 6) & 3) != 3 && pos <= maxCodeEnd) {
            ins.length = pos - offset;
            ins.text = std::string("lea ") + makeRegName(regIdx, opSize, hasRex) + ", " + src;
            return ins;
        }
    }

    if ((op == 0xC6 || op == 0xC7) && pos < maxCodeEnd && !prefix67) {
        if (op == 0xC6 && (prefix66 || rexW)) return makeFallbackByte(buf, offset);
        uint8_t modrm = buf[pos++];
        if (((modrm >> 3) & 7) == 0 && !rexR) {
            int sz = (op == 0xC6) ? 8 : opSize;
            std::string dst = (defaultBits == 16)
                ? parseRM16(buf, pos, modrm, sz, true)
                : parseRM3264(buf, pos, modrm, defaultBits, sz, rexB, rexX, true);
            size_t immBytes = (op == 0xC6) ? 1 : ((opSize == 16) ? 2 : 4);
            if (!dst.empty() && pos + immBytes <= maxCodeEnd) {
                uint32_t imm = 0;
                if (immBytes == 1) imm = buf[pos];
                else if (immBytes == 2) imm = readU16(buf, pos);
                else imm = readU32(buf, pos);
                pos += immBytes;
                ins.length = pos - offset;
                ins.text = "mov " + dst + ", strict " + std::string(sizeKeyword(immBytes * 8)) + " " + formatHex(imm);
                return ins;
            }
        }
    }

    if ((op == 0x88 || op == 0x89 || op == 0x8A || op == 0x8B ||
         op == 0x30 || op == 0x31 || op == 0x32 || op == 0x33 ||
         op == 0x38 || op == 0x39 || op == 0x3A || op == 0x3B ||
         op == 0x00 || op == 0x01 || op == 0x02 || op == 0x03 ||
         op == 0x28 || op == 0x29 || op == 0x2A || op == 0x2B ||
         op == 0x08 || op == 0x09 || op == 0x0A || op == 0x0B ||
         op == 0x20 || op == 0x21 || op == 0x22 || op == 0x23 ||
         op == 0x84 || op == 0x85) && pos < maxCodeEnd && !prefix67) {
        bool isWord = (op & 1) != 0;
        if (!isWord && (prefix66 || rexW)) return makeFallbackByte(buf, offset);
        uint8_t modrm = buf[pos++];
        uint8_t regField = (modrm >> 3) & 7;
        uint8_t regIdx = regField | (rexR ? 8 : 0);
        bool regFirst = (op & 2) != 0;

        if ((op & 0xFC) == 0x88 && regField == 0) {
            uint8_t mod = (modrm >> 6) & 3;
            uint8_t rmField = modrm & 7;
            if (mod == 0) {
                if (defaultBits == 16 && rmField == 6) return makeFallbackByte(buf, offset);
                if (defaultBits != 16 && rmField == 5) return makeFallbackByte(buf, offset);
            }
        }

        const char* mnem = "mov";
        if ((op & 0xF8) == 0x30) mnem = "xor";
        else if ((op & 0xF8) == 0x38) mnem = "cmp";
        else if ((op & 0xF8) == 0x00) mnem = "add";
        else if ((op & 0xF8) == 0x28) mnem = "sub";
        else if ((op & 0xF8) == 0x08) mnem = "or";
        else if ((op & 0xF8) == 0x20) mnem = "and";
        else if ((op & 0xFE) == 0x84) { mnem = "test"; regFirst = false; }

        int sz = isWord ? opSize : 8;
        std::string rmOp = (defaultBits == 16)
            ? parseRM16(buf, pos, modrm, sz, false)
            : parseRM3264(buf, pos, modrm, defaultBits, sz, rexB, rexX, false);
        if (!rmOp.empty() && pos <= maxCodeEnd) {
            const char* rName = makeRegName(regIdx, sz, hasRex);
            ins.length = pos - offset;
            if (regFirst) ins.text = std::string(mnem) + " " + rName + ", " + rmOp;
            else ins.text = std::string(mnem) + " " + rmOp + ", " + rName;
            return ins;
        }
    }

    if ((op == 0x8E || op == 0x8C) && pos < maxCodeEnd && defaultBits != 64 && noPrefix) {
        uint8_t modrm = buf[pos++];
        if (((modrm >> 6) & 3) == 3) {
            uint8_t sreg = (modrm >> 3) & 7;
            uint8_t rm = modrm & 7;
            const char* sName = sregName(sreg);
            if (sName[0] != '\0') {
                if (op == 0x8E && sreg == 1) return makeFallbackByte(buf, offset);
                ins.length = pos - offset;
                if (op == 0x8E) ins.text = std::string("mov ") + sName + ", " + reg16Name(rm);
                else ins.text = std::string("mov ") + reg16Name(rm) + ", " + sName;
                return ins;
            }
        }
    }

    return makeFallbackByte(buf, offset);
}
static bool isPrintableAscii(uint8_t c) {
    return (c >= 0x20 && c <= 0x7E);
}

static std::string makeOutPath(const std::string& inPath) {
    size_t dot = inPath.find_last_of('.');
    size_t slash = inPath.find_last_of("\\/");
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        return inPath.substr(0, dot) + ".asm";
    }
    return inPath + ".asm";
}

static int detectBitness(const std::vector<uint8_t>& data) {
    if (data.size() >= 0x40 && data[0] == 'M' && data[1] == 'Z') {
        uint32_t peOff = readU32(data, 0x3C);
        if (peOff + 0x1A <= data.size() &&
            data[peOff] == 'P' && data[peOff + 1] == 'E' &&
            data[peOff + 2] == 0 && data[peOff + 3] == 0) {
            uint16_t optMagic = readU16(data, peOff + 0x18);
            if (optMagic == 0x020B) return 64;
            if (optMagic == 0x010B) return 32;
        }
    }

    if (data.size() == 512 && data[510] == 0x55 && data[511] == 0xAA) {
        return 16;
    }

    size_t scanLen = std::min<size_t>(data.size(), 512);
    int score32 = 0;
    for (size_t i = 0; i + 2 < scanLen; ++i) {
        if (data[i] == 0x55 && ((data[i + 1] == 0x89 && data[i + 2] == 0xE5) ||
                                (data[i + 1] == 0x8B && data[i + 2] == 0xEC))) {
            score32 += 5;
        }
        if (data[i] == 0x8B && (data[i + 1] == 0x45 || data[i + 1] == 0x75 || data[i + 1] == 0x55)) {
            score32 += 2;
        }
        if (data[i] == 0x83 && (data[i + 1] == 0xEC || data[i + 1] == 0xC4)) {
            score32 += 2;
        }
    }
    if (score32 >= 4) return 32;
    return 16;
}

int main(int argc, char* argv[]) {
    std::string inPath;
    int forcedBits = 0;

    if (argc >= 2) {
        inPath = argv[1];
        if (argc >= 3) {
            forcedBits = std::atoi(argv[2]);
        }
    } else {
        std::printf("Input binary path: ");
        char pathBuf[1024];
        if (!std::fgets(pathBuf, sizeof(pathBuf), stdin)) return 1;
        size_t len = std::strlen(pathBuf);
        while (len > 0 && (pathBuf[len - 1] == '\n' || pathBuf[len - 1] == '\r' || pathBuf[len - 1] == '"')) {
            pathBuf[--len] = '\0';
        }
        char* start = pathBuf;
        while (*start == '"' || *start == ' ') start++;
        inPath = start;
    }

    if (inPath.empty()) return 1;

    FILE* f = std::fopen(inPath.c_str(), "rb");
    if (!f) {
        std::printf("Error: cannot open %s\n", inPath.c_str());
        return 1;
    }

    std::fseek(f, 0, SEEK_END);
    long fileSize = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);

    if (fileSize <= 0 || fileSize > 67108864) {
        std::fclose(f);
        std::printf("Error: invalid file size\n");
        return 1;
    }

    std::vector<uint8_t> data(static_cast<size_t>(fileSize));
    size_t readCount = std::fread(&data[0], 1, data.size(), f);
    std::fclose(f);
    if (readCount != data.size()) return 1;

    int bits = (forcedBits == 16 || forcedBits == 32 || forcedBits == 64)
        ? forcedBits
        : detectBitness(data);

    bool hasOrg = false;
    uint32_t orgAddr = 0x100;
    size_t codeStart = 0;
    size_t codeEnd = data.size();

    if (bits == 16) {
        hasOrg = true;
        if (data.size() == 512 && data[510] == 0x55 && data[511] == 0xAA) {
            orgAddr = 0x7C00;
        } else {
            orgAddr = 0x100;
        }
    }

    std::vector<bool> isAsciiData(data.size(), false);
    for (size_t i = 0; i < data.size();) {
        if (isPrintableAscii(data[i])) {
            size_t j = i;
            while (j < data.size() && isPrintableAscii(data[j])) j++;
            if (j - i >= 5) {
                for (size_t k = i; k < j; ++k) isAsciiData[k] = true;
            }
            i = j;
        } else {
            i++;
        }
    }

    std::vector<Instruction> instructions;
    std::vector<bool> validBoundary(data.size() + 1, false);
    std::vector<bool> labelNeeded(data.size() + 1, false);

    size_t cursor = codeStart;
    while (cursor < codeEnd) {
        validBoundary[cursor] = true;
        if (isAsciiData[cursor]) {
            size_t endStr = cursor;
            while (endStr < codeEnd && isAsciiData[endStr]) endStr++;
            Instruction ins;
            ins.offset = cursor;
            ins.length = endStr - cursor;
            ins.hasTarget = false;
            ins.targetOffset = 0;
            ins.isShortJump = false;
            std::string s = "db ";
            bool inQuotes = false;
            bool firstPart = true;
            for (size_t k = cursor; k < endStr; ++k) {
                if (data[k] == '\'') {
                    if (inQuotes) {
                        s += "'";
                        inQuotes = false;
                    }
                    if (!firstPart) s += ", ";
                    s += "0x27";
                    firstPart = false;
                } else {
                    if (!inQuotes) {
                        if (!firstPart) s += ", ";
                        s += "'";
                        inQuotes = true;
                        firstPart = false;
                    }
                    s += static_cast<char>(data[k]);
                }
            }
            if (inQuotes) s += "'";
            ins.text = s;
            instructions.push_back(ins);
            cursor = endStr;
            continue;
        }

        Instruction ins = decodeOne(data, cursor, bits, codeEnd);
        if (ins.length == 0) ins.length = 1;
        instructions.push_back(ins);
        cursor += ins.length;
    }
    validBoundary[codeEnd] = true;

    for (size_t i = 0; i < instructions.size(); ++i) {
        if (instructions[i].hasTarget) {
            size_t tgt = instructions[i].targetOffset;
            if (tgt <= codeEnd && validBoundary[tgt]) {
                labelNeeded[tgt] = true;
            } else {
                instructions[i].hasTarget = false;
                instructions[i].text = formatBytesDb(data, instructions[i].offset, instructions[i].length);
            }
        }
    }

    std::string outPath = makeOutPath(inPath);
    FILE* out = std::fopen(outPath.c_str(), "wb");
    if (!out) {
        std::printf("Error: cannot write %s\n", outPath.c_str());
        return 1;
    }

    std::fprintf(out, "BITS %d\r\n", bits);
    if (hasOrg) {
        std::fprintf(out, "ORG 0x%X\r\n", orgAddr);
    }
    std::fprintf(out, "\r\n");

    size_t i = 0;
    while (i < instructions.size()) {
        const Instruction& ins = instructions[i];
        if (labelNeeded[ins.offset]) {
            std::fprintf(out, "loc_%04X:\r\n", static_cast<unsigned int>(ins.offset));
        }

        if (!ins.hasTarget && ins.length == 1 && data[ins.offset] == 0x00) {
            size_t zeroRun = 1;
            while (i + zeroRun < instructions.size() &&
                   !instructions[i + zeroRun].hasTarget &&
                   instructions[i + zeroRun].length == 1 &&
                   data[instructions[i + zeroRun].offset] == 0x00 &&
                   !labelNeeded[instructions[i + zeroRun].offset]) {
                zeroRun++;
            }
            if (zeroRun >= 8) {
                std::fprintf(out, "    times %u db 0x00\r\n", static_cast<unsigned int>(zeroRun));
                i += zeroRun;
                continue;
            }
        }

        if (ins.hasTarget) {
            char line[128];
            std::snprintf(line, sizeof(line), "    %s loc_%04X\r\n",
                          ins.mnemonic.c_str(),
                          static_cast<unsigned int>(ins.targetOffset));
            std::fputs(line, out);
        } else {
            std::fprintf(out, "    %s\r\n", ins.text.c_str());
        }
        i++;
    }

    if (labelNeeded[codeEnd]) {
        std::fprintf(out, "loc_%04X:\r\n", static_cast<unsigned int>(codeEnd));
    }

    std::fclose(out);
    std::printf("Detected: %d-bit\nSaved: %s\n", bits, outPath.c_str());
    return 0;
}
