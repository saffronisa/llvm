//===-- SaffronMCAsmInfo.cpp - Saffron asm properties ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SaffronMCAsmInfo.h"
#include "SaffronBaseInfo.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Triple.h"

using namespace llvm;

void SaffronMCAsmInfo::anchor() {}

SaffronMCAsmInfo::SaffronMCAsmInfo(const Triple &, const MCTargetOptions &Opts)
    : MCAsmInfoELF(Opts) {
  CodePointerSize = 8;
  CalleeSaveStackSlotSize = 8;
  IsLittleEndian = true;
  // ';' starts a comment, as in vasm. Statements are separated by newlines
  // (or "%%").
  CommentString = ";";
  SeparatorString = "%%";
  InternalSymbolPrefix = ".L";
  Data64bitsDirective = "\t.quad\t";
  SupportsDebugInformation = true;
  // No unwind tables yet: the prologue emits no CFI (Triple default: None).
  // One instruction is one 32-byte bundle.
  MinInstAlignment = 32;
}

void SaffronMCAsmInfo::printSpecifierExpr(raw_ostream &OS,
                                          const MCSpecifierExpr &Expr) const {
  switch (Expr.getSpecifier()) {
  case Saffron::S_LO24:
    OS << "%lo24(";
    break;
  case Saffron::S_HI24:
    OS << "%hi24(";
    break;
  default:
    printExpr(OS, *Expr.getSubExpr());
    return;
  }
  printExpr(OS, *Expr.getSubExpr());
  OS << ')';
}
