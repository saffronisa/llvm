//===-- SaffronInstPrinter.cpp - Print Saffron MCInsts --------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Prints vasm syntax. Registers print as rN / fN by default; the
// "abi-names" option (llvm-objdump -M abi-names) prints a0, sp, ... instead.
//
// A disassembled bundle with more than one active slot arrives as a BUNDLE
// MCInst: operand 0 is the header PRED register number, the rest are the
// slot operations in execution order (slots 1-3, then slot 0). It prints as
//   [pred rN %% ]op1 || op2 || ...
//
//===----------------------------------------------------------------------===//

#include "SaffronInstPrinter.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSymbol.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

#define PRINT_ALIAS_INSTR
#include "SaffronGenAsmWriter.inc"

bool SaffronInstPrinter::applyTargetSpecificCLOption(StringRef Opt) {
  if (Opt == "abi-names") {
    UseABINames = true;
    return true;
  }
  if (Opt == "numeric") {
    UseABINames = false;
    return true;
  }
  return false;
}

void SaffronInstPrinter::printRegName(raw_ostream &O, MCRegister Reg) {
  const char *Name = UseABINames && Reg.id() >= Saffron::R0 &&
                                 Reg.id() <= Saffron::R31
                         ? getRegisterName(Reg, Saffron::ABIRegAltName)
                         : getRegisterName(Reg);
  markup(O, Markup::Register) << Name;
}

void SaffronInstPrinter::printOne(const MCInst *MI, uint64_t Address,
                                  raw_ostream &O) {
  if (!printAliasInstr(MI, Address, O))
    printInstruction(MI, Address, O);
}

void SaffronInstPrinter::printInst(const MCInst *MI, uint64_t Address,
                                   StringRef Annot, const MCSubtargetInfo &STI,
                                   raw_ostream &O) {
  if (MI->getOpcode() == Saffron::BUNDLE) {
    int64_t Pred = MI->getOperand(0).getImm();
    if (Pred)
      O << "\tpred\t" << getRegisterName(Saffron::R0 + Pred) << " %%";
    for (unsigned I = 1, E = MI->getNumOperands(); I != E; ++I) {
      // Each operation prints as "\tmnemonic\toperands"; inside a bundle
      // the leading tab is replaced by the separator.
      std::string Str;
      raw_string_ostream OS(Str);
      printOne(MI->getOperand(I).getInst(), Address, OS);
      StringRef Text = StringRef(Str).ltrim('\t');
      O << (I > 1 ? " || " : "\t") << Text;
    }
  } else {
    printOne(MI, Address, O);
  }
  printAnnotation(O, Annot);
}

void SaffronInstPrinter::printOperand(const MCInst *MI, unsigned OpNo,
                                      raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isReg()) {
    printRegName(O, Op.getReg());
    return;
  }
  if (Op.isImm()) {
    markup(O, Markup::Immediate) << formatImm(Op.getImm());
    return;
  }
  assert(Op.isExpr() && "unknown operand kind");
  MAI.printExpr(O, *Op.getExpr());
}

void SaffronInstPrinter::printImm(const MCInst *MI, unsigned OpNo,
                                  raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (Op.isImm()) {
    markup(O, Markup::Immediate) << '#' << formatImm(Op.getImm());
    return;
  }
  O << '#';
  MAI.printExpr(O, *Op.getExpr());
}

void SaffronInstPrinter::printMemOff(const MCInst *MI, unsigned OpNo,
                                     raw_ostream &O) {
  printOperand(MI, OpNo, O);
}

void SaffronInstPrinter::printBranchTarget(const MCInst *MI, uint64_t Address,
                                           unsigned OpNo, raw_ostream &O) {
  const MCOperand &Op = MI->getOperand(OpNo);
  if (!Op.isImm()) {
    MAI.printExpr(O, *Op.getExpr());
    return;
  }
  int64_t Off = static_cast<int32_t>(Op.getImm());
  if (PrintBranchImmAsAddress) {
    markup(O, Markup::Target) << formatHex(Address + Off);
    return;
  }
  // Relative to the start of this bundle, i.e. to '.'.
  O << '.';
  if (Off >= 0)
    O << '+';
  O << Off;
}
