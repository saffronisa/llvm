//===-- Saffron.h - Top-level interface for Saffron -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_SAFFRON_H
#define LLVM_LIB_TARGET_SAFFRON_SAFFRON_H

#include "llvm/Pass.h"
#include "llvm/Support/CodeGen.h"

namespace llvm {
class AsmPrinter;
class FunctionPass;
class MCInst;
class MachineInstr;
class PassRegistry;
class SaffronTargetMachine;

FunctionPass *createSaffronISelDag(SaffronTargetMachine &TM,
                                   CodeGenOptLevel OptLevel);
FunctionPass *createSaffronPacketizer();

void lowerSaffronMachineInstrToMCInst(const MachineInstr *MI, MCInst &OutMI,
                                      AsmPrinter &AP);

void initializeSaffronAsmPrinterPass(PassRegistry &);
void initializeSaffronDAGToDAGISelLegacyPass(PassRegistry &);
void initializeSaffronPacketizerPass(PassRegistry &);
} // namespace llvm

#endif
