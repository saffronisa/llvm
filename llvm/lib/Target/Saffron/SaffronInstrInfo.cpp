//===-- SaffronInstrInfo.cpp - Saffron instruction information ------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SaffronInstrInfo.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "SaffronSubtarget.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineMemOperand.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Target/TargetMachine.h"

#define GET_INSTRINFO_CTOR_DTOR
#include "SaffronGenInstrInfo.inc"

using namespace llvm;

SaffronInstrInfo::SaffronInstrInfo(const SaffronSubtarget &STI)
    : SaffronGenInstrInfo(STI, RI, Saffron::ADJCALLSTACKDOWN,
                          Saffron::ADJCALLSTACKUP),
      RI() {}

unsigned SaffronInstrInfo::getBranchOpcode(SaffronCC::CondCode CC) {
  switch (CC) {
  case SaffronCC::EQ:  return Saffron::BEQ;
  case SaffronCC::NE:  return Saffron::BNE;
  case SaffronCC::LT:  return Saffron::BLT;
  case SaffronCC::GE:  return Saffron::BGE;
  case SaffronCC::LTU: return Saffron::BLTU;
  case SaffronCC::GEU: return Saffron::BGEU;
  case SaffronCC::MI:  return Saffron::BMI;
  case SaffronCC::PL:  return Saffron::BPL;
  default:
    llvm_unreachable("invalid Saffron condition code");
  }
}

SaffronCC::CondCode SaffronInstrInfo::getCondFromBranchOpc(unsigned Opc) {
  switch (Opc) {
  case Saffron::BEQ:  return SaffronCC::EQ;
  case Saffron::BNE:  return SaffronCC::NE;
  case Saffron::BLT:  return SaffronCC::LT;
  case Saffron::BGE:  return SaffronCC::GE;
  case Saffron::BLTU: return SaffronCC::LTU;
  case Saffron::BGEU: return SaffronCC::GEU;
  case Saffron::BMI:  return SaffronCC::MI;
  case Saffron::BPL:  return SaffronCC::PL;
  default:            return SaffronCC::Invalid;
  }
}

void SaffronInstrInfo::copyPhysReg(MachineBasicBlock &MBB,
                                   MachineBasicBlock::iterator I,
                                   const DebugLoc &DL, Register DestReg,
                                   Register SrcReg, bool KillSrc,
                                   bool RenamableDest, bool RenamableSrc) const {
  if (Saffron::GPRRegClass.contains(DestReg, SrcReg)) {
    BuildMI(MBB, I, DL, get(Saffron::MOV), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrc));
    return;
  }
  if (Saffron::FPRRegClass.contains(DestReg, SrcReg)) {
    // No FP register move: go through `at` (FMOVI leaves FLAGS alone).
    BuildMI(MBB, I, DL, get(Saffron::FMOVI_F2I), Saffron::R31)
        .addReg(SrcReg, getKillRegState(KillSrc));
    BuildMI(MBB, I, DL, get(Saffron::FMOVI_I2F), DestReg)
        .addReg(Saffron::R31, RegState::Kill);
    return;
  }
  if (Saffron::FPRRegClass.contains(DestReg) &&
      Saffron::GPRRegClass.contains(SrcReg)) {
    BuildMI(MBB, I, DL, get(Saffron::FMOVI_I2F), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrc));
    return;
  }
  if (Saffron::GPRRegClass.contains(DestReg) &&
      Saffron::FPRRegClass.contains(SrcReg)) {
    BuildMI(MBB, I, DL, get(Saffron::FMOVI_F2I), DestReg)
        .addReg(SrcReg, getKillRegState(KillSrc));
    return;
  }
  llvm_unreachable("Saffron: impossible register copy");
}

static MachineMemOperand *getFrameMMO(MachineBasicBlock &MBB, int FI,
                                      MachineMemOperand::Flags F) {
  MachineFunction &MF = *MBB.getParent();
  MachineFrameInfo &MFI = MF.getFrameInfo();
  return MF.getMachineMemOperand(MachinePointerInfo::getFixedStack(MF, FI), F,
                                 MFI.getObjectSize(FI),
                                 MFI.getObjectAlign(FI));
}

void SaffronInstrInfo::storeRegToStackSlot(
    MachineBasicBlock &MBB, MachineBasicBlock::iterator MI, Register SrcReg,
    bool IsKill, int FI, const TargetRegisterClass *RC, Register VReg,
    MachineInstr::MIFlag Flags) const {
  DebugLoc DL = MI != MBB.end() ? MI->getDebugLoc() : DebugLoc();
  unsigned Opc;
  if (Saffron::GPRRegClass.hasSubClassEq(RC))
    Opc = Saffron::ST_OFF;
  else if (Saffron::FPRRegClass.hasSubClassEq(RC))
    Opc = Saffron::FST;
  else
    llvm_unreachable("Saffron: cannot spill this register class");
  BuildMI(MBB, MI, DL, get(Opc))
      .addFrameIndex(FI)
      .addImm(0)
      .addReg(SrcReg, getKillRegState(IsKill))
      .addMemOperand(getFrameMMO(MBB, FI, MachineMemOperand::MOStore))
      .setMIFlag(Flags);
}

void SaffronInstrInfo::loadRegFromStackSlot(
    MachineBasicBlock &MBB, MachineBasicBlock::iterator MI, Register DestReg,
    int FI, const TargetRegisterClass *RC, Register VReg, unsigned SubReg,
    MachineInstr::MIFlag Flags) const {
  DebugLoc DL = MI != MBB.end() ? MI->getDebugLoc() : DebugLoc();
  unsigned Opc;
  if (Saffron::GPRRegClass.hasSubClassEq(RC))
    Opc = Saffron::LD_OFF;
  else if (Saffron::FPRRegClass.hasSubClassEq(RC))
    Opc = Saffron::FLD;
  else
    llvm_unreachable("Saffron: cannot reload this register class");
  BuildMI(MBB, MI, DL, get(Opc), DestReg)
      .addFrameIndex(FI)
      .addImm(0)
      .addMemOperand(getFrameMMO(MBB, FI, MachineMemOperand::MOLoad))
      .setMIFlag(Flags);
}

Register SaffronInstrInfo::isLoadFromStackSlot(const MachineInstr &MI,
                                               int &FI) const {
  if ((MI.getOpcode() == Saffron::LD_OFF || MI.getOpcode() == Saffron::FLD) &&
      MI.getOperand(1).isFI() && MI.getOperand(2).isImm() &&
      MI.getOperand(2).getImm() == 0) {
    FI = MI.getOperand(1).getIndex();
    return MI.getOperand(0).getReg();
  }
  return Register();
}

Register SaffronInstrInfo::isStoreToStackSlot(const MachineInstr &MI,
                                              int &FI) const {
  if ((MI.getOpcode() == Saffron::ST_OFF || MI.getOpcode() == Saffron::FST) &&
      MI.getOperand(0).isFI() && MI.getOperand(1).isImm() &&
      MI.getOperand(1).getImm() == 0) {
    FI = MI.getOperand(0).getIndex();
    return MI.getOperand(2).getReg();
  }
  return Register();
}

// Each instruction is emitted as a whole 32-byte bundle.
unsigned SaffronInstrInfo::getInstSizeInBytes(const MachineInstr &MI) const {
  // A packed bundle is one 32-byte bundle; its operations add nothing.
  if (MI.isBundle())
    return Saffron::BundleBytes;
  if (MI.isInsideBundle() || MI.isMetaInstruction() ||
      MI.getDesc().isPseudo())
    return 0;
  if (MI.getOpcode() == TargetOpcode::INLINEASM ||
      MI.getOpcode() == TargetOpcode::INLINEASM_BR) {
    const MachineFunction *MF = MI.getParent()->getParent();
    return getInlineAsmLength(MI.getOperand(0).getSymbolName(),
                              MF->getTarget().getMCAsmInfo());
  }
  return Saffron::BundleBytes;
}

bool SaffronInstrInfo::analyzeBranch(MachineBasicBlock &MBB,
                                     MachineBasicBlock *&TBB,
                                     MachineBasicBlock *&FBB,
                                     SmallVectorImpl<MachineOperand> &Cond,
                                     bool AllowModify) const {
  TBB = FBB = nullptr;
  Cond.clear();

  MachineBasicBlock::iterator I = MBB.getLastNonDebugInstr();
  if (I == MBB.end() || !isUnpredicatedTerminator(*I))
    return false;

  // Collect the terminators, last first.
  SmallVector<MachineInstr *, 4> Terms;
  for (;;) {
    if (!I->isDebugInstr()) {
      if (!isUnpredicatedTerminator(*I))
        break;
      Terms.push_back(&*I);
    }
    if (I == MBB.begin())
      break;
    --I;
  }

  auto IsUncond = [](const MachineInstr *MI) {
    return MI->getOpcode() == Saffron::BRA;
  };
  auto CondOf = [](const MachineInstr *MI) {
    return getCondFromBranchOpc(MI->getOpcode());
  };

  if (Terms.size() == 1) {
    MachineInstr *Last = Terms[0];
    if (IsUncond(Last)) {
      TBB = Last->getOperand(0).getMBB();
      return false;
    }
    SaffronCC::CondCode CC = CondOf(Last);
    if (CC == SaffronCC::Invalid)
      return true; // indirect branch, return, ...
    TBB = Last->getOperand(0).getMBB();
    Cond.push_back(MachineOperand::CreateImm(CC));
    return false;
  }

  if (Terms.size() == 2) {
    MachineInstr *Last = Terms[0], *First = Terms[1];
    if (!IsUncond(Last))
      return true;
    if (IsUncond(First)) {
      // Two unconditional branches: the second is dead.
      TBB = First->getOperand(0).getMBB();
      if (AllowModify)
        Last->eraseFromParent();
      return false;
    }
    SaffronCC::CondCode CC = CondOf(First);
    if (CC == SaffronCC::Invalid)
      return true;
    TBB = First->getOperand(0).getMBB();
    FBB = Last->getOperand(0).getMBB();
    Cond.push_back(MachineOperand::CreateImm(CC));
    return false;
  }

  return true;
}

unsigned SaffronInstrInfo::removeBranch(MachineBasicBlock &MBB,
                                        int *BytesRemoved) const {
  unsigned Count = 0;
  MachineBasicBlock::iterator I = MBB.end();
  while (I != MBB.begin()) {
    --I;
    if (I->isDebugInstr())
      continue;
    if (I->getOpcode() != Saffron::BRA &&
        getCondFromBranchOpc(I->getOpcode()) == SaffronCC::Invalid)
      break;
    I->eraseFromParent();
    I = MBB.end();
    ++Count;
  }
  if (BytesRemoved)
    *BytesRemoved = Count * Saffron::BundleBytes;
  return Count;
}

unsigned SaffronInstrInfo::insertBranch(MachineBasicBlock &MBB,
                                        MachineBasicBlock *TBB,
                                        MachineBasicBlock *FBB,
                                        ArrayRef<MachineOperand> Cond,
                                        const DebugLoc &DL,
                                        int *BytesAdded) const {
  assert(TBB && "insertBranch must not be told to insert a fallthrough");
  unsigned Count = 0;
  if (Cond.empty()) {
    BuildMI(&MBB, DL, get(Saffron::BRA)).addMBB(TBB);
    Count = 1;
  } else {
    auto CC = SaffronCC::CondCode(Cond[0].getImm());
    BuildMI(&MBB, DL, get(getBranchOpcode(CC))).addMBB(TBB);
    Count = 1;
    if (FBB) {
      BuildMI(&MBB, DL, get(Saffron::BRA)).addMBB(FBB);
      ++Count;
    }
  }
  if (BytesAdded)
    *BytesAdded = Count * Saffron::BundleBytes;
  return Count;
}

bool SaffronInstrInfo::reverseBranchCondition(
    SmallVectorImpl<MachineOperand> &Cond) const {
  assert(Cond.size() == 1 && "invalid Saffron branch condition");
  Cond[0].setImm(
      SaffronCC::getOppositeCondition(SaffronCC::CondCode(Cond[0].getImm())));
  return false;
}
