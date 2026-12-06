//===-- SaffronPacketizer.cpp - Pack operations into Saffron bundles ------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Saffron runs the slots of a bundle one after the other: ALU slots 1, 2, 3,
// then the control slot 0. Each slot writes registers, FLAGS and memory
// before the next one starts (docs/isa.md §5.1). A run of up to three ALU
// operations followed by at most one control operation therefore means the
// same thing packed into one bundle, in program order, as it does spread
// over one bundle per operation. Dependences inside the run need no check:
// a compare and the branch that tests it, or an address and the load that
// uses it, share a bundle. Faults are precise per slot and resume after the
// committed slots (§6.2); interrupts are taken between bundles.
//
// So the packetizer is a greedy pass over each basic block in program
// order. A bundle ends:
//   - after a control operation (it runs last, so nothing after it in
//     program order may join; a CALL's return address is the next bundle);
//   - when its three ALU slots are full;
//   - before and after an instruction that must stay alone: inline asm (its
//     text becomes bundles of its own), labels and CFI, and instructions
//     with symbols attached before or after them;
//   - at the end of the block (block starts are branch targets, which must
//     be bundle starts).
// Debug instructions between members move to just after the bundle.
//
// One cycle per bundle is Yardland's cost model, so the bundle count is the
// cost; the order the scheduler picked is kept.
//
//===----------------------------------------------------------------------===//

#include "Saffron.h"
#include "llvm/CodeGen/MachineBasicBlock.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineFunctionPass.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineInstrBundle.h"
#include "llvm/Support/CommandLine.h"

using namespace llvm;

#define DEBUG_TYPE "saffron-packetizer"

static cl::opt<bool>
    EnablePacketizer("saffron-packetize", cl::Hidden, cl::init(true),
                     cl::desc("Pack operations into Saffron bundles"));

namespace {

class SaffronPacketizer : public MachineFunctionPass {
public:
  static char ID;
  SaffronPacketizer() : MachineFunctionPass(ID) {}

  StringRef getPassName() const override { return "Saffron Packetizer"; }

  MachineFunctionProperties getRequiredProperties() const override {
    return MachineFunctionProperties().setNoVRegs();
  }

  bool runOnMachineFunction(MachineFunction &MF) override;

private:
  bool packBlock(MachineBasicBlock &MBB);
};

} // end anonymous namespace

char SaffronPacketizer::ID = 0;

INITIALIZE_PASS(SaffronPacketizer, DEBUG_TYPE, "Saffron Packetizer", false,
                false)

FunctionPass *llvm::createSaffronPacketizer() {
  return new SaffronPacketizer();
}

static bool isControl(const MachineInstr &MI) {
  return MI.getDesc().TSFlags & 1;
}

// May MI share a bundle with other operations?
static bool isPackable(const MachineInstr &MI) {
  if (MI.isMetaInstruction() || MI.isInlineAsm() || MI.isBundle() ||
      MI.isPseudo())
    return false;
  if (MI.getPreInstrSymbol() || MI.getPostInstrSymbol() ||
      MI.getHeapAllocMarker() || MI.getPCSections())
    return false;
  return true;
}

bool SaffronPacketizer::packBlock(MachineBasicBlock &MBB) {
  bool Changed = false;
  SmallVector<MachineInstr *, 4> Group;
  // Debug instructions seen since the last member (stay where they are if
  // the bundle ends here) and those between members (moved after it).
  SmallVector<MachineInstr *, 4> TrailingDebug, InnerDebug;
  unsigned NumAlu = 0;

  auto Close = [&]() {
    if (Group.size() > 1) {
      MachineBasicBlock::instr_iterator After =
          std::next(Group.back()->getIterator());
      for (MachineInstr *D : InnerDebug)
        MBB.splice(After, &MBB, D->getIterator());
      finalizeBundle(MBB, Group.front()->getIterator(),
                     std::next(Group.back()->getIterator()));
      Changed = true;
    }
    Group.clear();
    TrailingDebug.clear();
    InnerDebug.clear();
    NumAlu = 0;
  };

  for (MachineBasicBlock::instr_iterator I = MBB.instr_begin(),
                                         E = MBB.instr_end();
       I != E;) {
    MachineInstr &MI = *I++;
    if (MI.isDebugInstr()) {
      if (!Group.empty())
        TrailingDebug.push_back(&MI);
      continue;
    }
    if (!isPackable(MI)) {
      Close();
      continue;
    }
    bool Ctrl = isControl(MI);
    if (!Ctrl && NumAlu == 3)
      Close();
    InnerDebug.append(TrailingDebug.begin(), TrailingDebug.end());
    TrailingDebug.clear();
    Group.push_back(&MI);
    if (Ctrl)
      Close();
    else
      ++NumAlu;
  }
  Close();
  return Changed;
}

bool SaffronPacketizer::runOnMachineFunction(MachineFunction &MF) {
  if (!EnablePacketizer || skipFunction(MF.getFunction()))
    return false;
  bool Changed = false;
  for (MachineBasicBlock &MBB : MF)
    Changed |= packBlock(MBB);
  return Changed;
}
