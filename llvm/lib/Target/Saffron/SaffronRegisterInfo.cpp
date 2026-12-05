//===-- SaffronRegisterInfo.cpp - Saffron register information ------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SaffronRegisterInfo.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "SaffronFrameLowering.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/TargetFrameLowering.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/MathExtras.h"

#define GET_REGINFO_TARGET_DESC
#include "SaffronGenRegisterInfo.inc"

using namespace llvm;

SaffronRegisterInfo::SaffronRegisterInfo()
    : SaffronGenRegisterInfo(Saffron::R1) {}

const MCPhysReg *
SaffronRegisterInfo::getCalleeSavedRegs(const MachineFunction *) const {
  return CSR_SaveList;
}

const uint32_t *
SaffronRegisterInfo::getCallPreservedMask(const MachineFunction &,
                                          CallingConv::ID) const {
  return CSR_RegMask;
}

BitVector SaffronRegisterInfo::getReservedRegs(const MachineFunction &MF) const {
  BitVector Reserved(getNumRegs());
  Reserved.set(Saffron::R0);  // zero
  Reserved.set(Saffron::R2);  // sp
  Reserved.set(Saffron::R30); // tp
  Reserved.set(Saffron::R31); // at: scratch for copies and long offsets
  Reserved.set(Saffron::FLAGS);
  if (getFrameLowering(MF)->hasFP(MF))
    Reserved.set(Saffron::R18); // s0 / fp
  return Reserved;
}

Register SaffronRegisterInfo::getFrameRegister(const MachineFunction &MF) const {
  return getFrameLowering(MF)->hasFP(MF) ? Saffron::R18 : Saffron::R2;
}

// Every instruction that takes a frame index has it as a base register
// operand followed by a signed 24-bit offset (LD/LDS/ST/FLD/FST with an
// offset, and the ADDI that materialises a frame address).
bool SaffronRegisterInfo::eliminateFrameIndex(MachineBasicBlock::iterator II,
                                              int SPAdj, unsigned FIOperandNum,
                                              RegScavenger *RS) const {
  assert(SPAdj == 0 && "unexpected SP adjustment");
  MachineInstr &MI = *II;
  MachineFunction &MF = *MI.getParent()->getParent();
  const TargetFrameLowering *TFI = getFrameLowering(MF);

  int FI = MI.getOperand(FIOperandNum).getIndex();
  Register FrameReg;
  int64_t Offset = TFI->getFrameIndexReference(MF, FI, FrameReg).getFixed() +
                   MI.getOperand(FIOperandNum + 1).getImm();

  if (!isInt<24>(Offset))
    report_fatal_error("Saffron: stack frame offset does not fit in 24 bits");

  MI.getOperand(FIOperandNum).ChangeToRegister(FrameReg, false);
  MI.getOperand(FIOperandNum + 1).ChangeToImmediate(Offset);
  return false;
}
