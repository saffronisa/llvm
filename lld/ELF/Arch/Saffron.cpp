//===- Saffron.cpp --------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Saffron is a 64-bit little-endian VLIW ISA (docs/isa.md and docs/abi.md in
// the saffron repository). Code is a sequence of 32-byte bundles. Only static
// linking is supported: no PLT, GOT, TLS or dynamic relocations.
//
// Relocation fields:
//   PCREL32       control slot target, bundle bytes 0-3, S + A - P, where P
//                 is the bundle address; must be a multiple of 32
//   IMM24/LO24/HI24  ALU slot imm24, slot bits [27:4]; r_offset is the first
//                 byte of the slot, so the field is bits [27:4] of the
//                 little-endian word at r_offset
//
//===----------------------------------------------------------------------===//

#include "Symbols.h"
#include "Target.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/Support/Endian.h"

using namespace llvm;
using namespace llvm::object;
using namespace llvm::support::endian;
using namespace llvm::ELF;
using namespace lld;
using namespace lld::elf;

namespace {
class Saffron final : public TargetInfo {
public:
  Saffron(Ctx &);
  RelExpr getRelExpr(RelType type, const Symbol &s,
                     const uint8_t *loc) const override;
  void relocate(uint8_t *loc, const Relocation &rel,
                uint64_t val) const override;
};
} // namespace

Saffron::Saffron(Ctx &ctx) : TargetInfo(ctx) {
  symbolicRel = R_SAFFRON_64;
  // The MMU uses 64 KiB pages.
  defaultMaxPageSize = 65536;
  defaultCommonPageSize = 65536;
  // Gaps in code are filled with zero bundles: SLOT_EN = 0, nothing runs.
  trapInstr = {0, 0, 0, 0};
}

RelExpr Saffron::getRelExpr(RelType type, const Symbol &s,
                            const uint8_t *loc) const {
  switch (type) {
  case R_SAFFRON_NONE:
    return R_NONE;
  case R_SAFFRON_64:
  case R_SAFFRON_32:
  case R_SAFFRON_IMM24:
  case R_SAFFRON_ABS_LO24:
  case R_SAFFRON_ABS_HI24:
    return R_ABS;
  case R_SAFFRON_PCREL32:
  case R_SAFFRON_PCREL_DATA32:
  case R_SAFFRON_PCREL_DATA64:
    return R_PC;
  default:
    Err(ctx) << getErrorLoc(ctx, loc) << "unknown relocation (" << type.v
             << ") against symbol " << &s;
    return R_NONE;
  }
}

// Replace slot bits [27:4] of the word at loc.
static void writeImm24(uint8_t *loc, uint64_t v) {
  write32le(loc, (read32le(loc) & ~0x0FFFFFF0u) | uint32_t((v & 0xFFFFFF) << 4));
}

void Saffron::relocate(uint8_t *loc, const Relocation &rel,
                       uint64_t val) const {
  switch (rel.type) {
  case R_SAFFRON_64:
  case R_SAFFRON_PCREL_DATA64:
    write64le(loc, val);
    break;
  case R_SAFFRON_32:
    checkIntUInt(ctx, loc, val, 32, rel);
    write32le(loc, val);
    break;
  case R_SAFFRON_PCREL_DATA32:
    checkInt(ctx, loc, val, 32, rel);
    write32le(loc, val);
    break;
  case R_SAFFRON_PCREL32:
    checkInt(ctx, loc, val, 32, rel);
    checkAlignment(ctx, loc, val, 32, rel);
    write32le(loc, val);
    break;
  case R_SAFFRON_IMM24:
    checkInt(ctx, loc, val, 24, rel);
    writeImm24(loc, val);
    break;
  case R_SAFFRON_ABS_LO24:
    writeImm24(loc, val);
    break;
  case R_SAFFRON_ABS_HI24:
    checkUInt(ctx, loc, val, 48, rel);
    writeImm24(loc, val >> 24);
    break;
  default:
    llvm_unreachable("unknown relocation");
  }
}

void elf::setSaffronTargetInfo(Ctx &ctx) { ctx.target.reset(new Saffron(ctx)); }
