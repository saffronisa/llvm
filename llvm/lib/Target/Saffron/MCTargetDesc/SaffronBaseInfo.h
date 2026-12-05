//===-- SaffronBaseInfo.h - Saffron encoding constants ----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Bundle layout shared by the code emitter, the asm backend and the
// disassembler. See docs/isa.md §2 in the Saffron repository.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_MCTARGETDESC_SAFFRONBASEINFO_H
#define LLVM_LIB_TARGET_SAFFRON_MCTARGETDESC_SAFFRONBASEINFO_H

#include <cstdint>

namespace llvm {
namespace Saffron {

constexpr unsigned BundleBytes = 32;
constexpr unsigned SlotBytes = 7;
constexpr unsigned NumSlots = 4;
constexpr unsigned HeaderOffset = 28;

// Header fields (32-bit little-endian word at byte 28).
constexpr unsigned HdrSlotEnShift = 12; // [15:12], bit n = slot n
constexpr unsigned HdrPredShift = 8;    // [11:8]

// Opcode written into unused slots.
constexpr uint64_t NopSlot = uint64_t(0x60) << 48;

// imm24 sits in slot bits [27:4].
constexpr unsigned Imm24Shift = 4;

inline unsigned slotOffset(unsigned Slot) { return Slot * SlotBytes; }

// Expression specifiers: %lo24(x) and %hi24(x).
enum Specifier : uint16_t {
  S_None = 0,
  S_LO24,
  S_HI24,
};

} // namespace Saffron
} // namespace llvm

#endif
