//===-- SaffronFixupKinds.h - Saffron fixup kinds ---------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_MCTARGETDESC_SAFFRONFIXUPKINDS_H
#define LLVM_LIB_TARGET_SAFFRON_MCTARGETDESC_SAFFRONFIXUPKINDS_H

#include "llvm/MC/MCFixup.h"

namespace llvm {
namespace Saffron {

// Control-slot fixups sit at the bundle start (byte 0). ALU-slot fixups sit
// at the first byte of their slot; the imm24 field starts 4 bits into it.
enum Fixups {
  fixup_saffron_pcrel32 = FirstTargetFixupKind, // ctrl target[31:0], S+A-B
  fixup_saffron_imm24,                          // ALU imm24, S+A signed
  fixup_saffron_lo24,                           // ALU imm24, (S+A)[23:0]
  fixup_saffron_hi24,                           // ALU imm24, (S+A)[47:24]

  LastTargetFixupKind,
  NumTargetFixupKinds = LastTargetFixupKind - FirstTargetFixupKind
};

} // namespace Saffron
} // namespace llvm

#endif
