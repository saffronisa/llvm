//===-- SaffronFrameLowering.cpp - Saffron frame lowering -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Frame layout (docs/abi.md §3.4): the stack grows down and sp stays 16-byte
// aligned. ra and the caller's fp, when saved, are at entry-sp - 8 and - 16,
// so that fp (= sp at entry) can be used to walk the frame chain.
//
//===----------------------------------------------------------------------===//

#include "SaffronFrameLowering.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "SaffronInstrInfo.h"
#include "SaffronSubtarget.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/Target/TargetOptions.h"

using namespace llvm;

SaffronFrameLowering::SaffronFrameLowering(const SaffronSubtarget &STI)
    : TargetFrameLowering(StackGrowsDown, Align(16), /*LocalAreaOffset=*/0,
                          Align(16), /*StackRealignable=*/false),
      STI(STI) {}

bool SaffronFrameLowering::hasFPImpl(const MachineFunction &MF) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  return MF.getTarget().Options.DisableFramePointerElim(MF) ||
         MFI.hasVarSizedObjects() || MFI.isFrameAddressTaken();
}

bool SaffronFrameLowering::hasReservedCallFrame(
    const MachineFunction &MF) const {
  return !MF.getFrameInfo().hasVarSizedObjects();
}

const TargetFrameLowering::SpillSlot *
SaffronFrameLowering::getCalleeSavedSpillSlots(unsigned &NumEntries) const {
  static const SpillSlot Slots[] = {{Saffron::R1, -8}, {Saffron::R18, -16}};
  NumEntries = std::size(Slots);
  return Slots;
}

void SaffronFrameLowering::determineCalleeSaves(MachineFunction &MF,
                                                BitVector &SavedRegs,
                                                RegScavenger *RS) const {
  TargetFrameLowering::determineCalleeSaves(MF, SavedRegs, RS);
  if (hasFP(MF)) {
    SavedRegs.set(Saffron::R1);
    SavedRegs.set(Saffron::R18);
  }
}

StackOffset
SaffronFrameLowering::getFrameIndexReference(const MachineFunction &MF, int FI,
                                             Register &FrameReg) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  // Object offsets are relative to sp at function entry.
  int64_t Offset = MFI.getObjectOffset(FI);
  // Callee-saved slots are always sp-relative: the prologue spills them
  // before fp is set up, and the epilogue restores them after sp has been
  // recomputed from fp.
  bool IsCSRSlot = llvm::any_of(MFI.getCalleeSavedInfo(),
                                [FI](const CalleeSavedInfo &CSI) {
                                  return CSI.getFrameIdx() == FI;
                                });
  if (hasFP(MF) && !IsCSRSlot) {
    FrameReg = Saffron::R18; // fp == entry sp
    return StackOffset::getFixed(Offset);
  }
  FrameReg = Saffron::R2;
  return StackOffset::getFixed(Offset + int64_t(MFI.getStackSize()));
}

// sp += Amount, using `at` for amounts beyond the 24-bit immediate.
static void adjustSP(MachineBasicBlock &MBB, MachineBasicBlock::iterator I,
                     const DebugLoc &DL, const SaffronInstrInfo &TII,
                     Register Dst, Register Src, int64_t Amount,
                     MachineInstr::MIFlag Flag) {
  if (Amount == 0 && Dst == Src)
    return;
  if (!isInt<24>(Amount))
    report_fatal_error("Saffron: stack frame larger than 8 MiB");
  BuildMI(MBB, I, DL, TII.get(Saffron::ADDI), Dst)
      .addReg(Src)
      .addImm(Amount)
      .setMIFlag(Flag);
}

void SaffronFrameLowering::emitPrologue(MachineFunction &MF,
                                        MachineBasicBlock &MBB) const {
  MachineFrameInfo &MFI = MF.getFrameInfo();
  const SaffronInstrInfo &TII = *STI.getInstrInfo();
  MachineBasicBlock::iterator MBBI = MBB.begin();
  DebugLoc DL;

  uint64_t StackSize = alignTo(MFI.getStackSize(), getStackAlign());
  MFI.setStackSize(StackSize);

  adjustSP(MBB, MBBI, DL, TII, Saffron::R2, Saffron::R2, -int64_t(StackSize),
           MachineInstr::FrameSetup);

  if (!hasFP(MF))
    return;

  // Skip the callee-saved register spills (one store per register; they
  // save the caller's fp), then point fp at the entry sp.
  std::advance(MBBI, MFI.getCalleeSavedInfo().size());
  BuildMI(MBB, MBBI, DL, TII.get(Saffron::ADDI), Saffron::R18)
      .addReg(Saffron::R2)
      .addImm(StackSize)
      .setMIFlag(MachineInstr::FrameSetup);
}

void SaffronFrameLowering::emitEpilogue(MachineFunction &MF,
                                        MachineBasicBlock &MBB) const {
  const MachineFrameInfo &MFI = MF.getFrameInfo();
  const SaffronInstrInfo &TII = *STI.getInstrInfo();
  MachineBasicBlock::iterator MBBI = MBB.getFirstTerminator();
  DebugLoc DL = MBBI != MBB.end() ? MBBI->getDebugLoc() : DebugLoc();
  uint64_t StackSize = MFI.getStackSize();

  if (MFI.hasVarSizedObjects()) {
    // sp moved: recompute it from fp before the callee-saved restores.
    // The restores (one load per register) sit right before the
    // terminator.
    MachineBasicBlock::iterator I =
        std::prev(MBBI, MFI.getCalleeSavedInfo().size());
    adjustSP(MBB, I, DL, TII, Saffron::R2, Saffron::R18, -int64_t(StackSize),
             MachineInstr::FrameDestroy);
  }

  adjustSP(MBB, MBBI, DL, TII, Saffron::R2, Saffron::R2, StackSize,
           MachineInstr::FrameDestroy);
}

MachineBasicBlock::iterator SaffronFrameLowering::eliminateCallFramePseudoInstr(
    MachineFunction &MF, MachineBasicBlock &MBB,
    MachineBasicBlock::iterator I) const {
  if (!hasReservedCallFrame(MF)) {
    const SaffronInstrInfo &TII = *STI.getInstrInfo();
    int64_t Amount = alignTo(I->getOperand(0).getImm(), getStackAlign());
    if (Amount != 0) {
      if (I->getOpcode() == Saffron::ADJCALLSTACKDOWN)
        Amount = -Amount;
      adjustSP(MBB, I, I->getDebugLoc(), TII, Saffron::R2, Saffron::R2, Amount,
               MachineInstr::NoFlags);
    }
  }
  return MBB.erase(I);
}
