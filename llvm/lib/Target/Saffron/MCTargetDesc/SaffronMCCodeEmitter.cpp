//===-- SaffronMCCodeEmitter.cpp - Convert Saffron code to bundles --------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Each MCInst becomes one 32-byte bundle. A single operation is laid out
// exactly like a solo instruction from the vasm Saffron backend: a control
// operation goes in slot 0, an ALU operation in slot 1, every other slot
// holds a NOP (opcode 0x60) and the header enables only the used slot.
//
// A BUNDLE MCInst (from the packetizer, the "op || op" assembler syntax or
// "pred rN") holds the header PRED register number as operand 0 and the
// operations in execution order after it: ALU operations fill slots 1, 2, 3
// in order and a control operation, which must come last, goes in slot 0.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronBaseInfo.h"
#include "MCTargetDesc/SaffronFixupKinds.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/ErrorHandling.h"

#define DEBUG_TYPE "mccodeemitter"

using namespace llvm;

namespace {

class SaffronMCCodeEmitter : public MCCodeEmitter {
  const MCInstrInfo &MCII;
  MCContext &Ctx;
  // Slot of the operation being encoded; imm24 fixups are relative to it.
  mutable unsigned CurSlot = 1;

public:
  SaffronMCCodeEmitter(const MCInstrInfo &MCII, MCContext &Ctx)
      : MCII(MCII), Ctx(Ctx) {}

  void encodeInstruction(const MCInst &MI, SmallVectorImpl<char> &CB,
                         SmallVectorImpl<MCFixup> &Fixups,
                         const MCSubtargetInfo &STI) const override;

  // TableGen'erated.
  uint64_t getBinaryCodeForInstr(const MCInst &MI,
                                 SmallVectorImpl<MCFixup> &Fixups,
                                 const MCSubtargetInfo &STI) const;

  uint64_t getMachineOpValue(const MCInst &MI, const MCOperand &MO,
                             SmallVectorImpl<MCFixup> &Fixups,
                             const MCSubtargetInfo &STI) const;

  uint64_t getImm24OpValue(const MCInst &MI, unsigned OpNo,
                           SmallVectorImpl<MCFixup> &Fixups,
                           const MCSubtargetInfo &STI) const;

  uint64_t getBranchTargetOpValue(const MCInst &MI, unsigned OpNo,
                                  SmallVectorImpl<MCFixup> &Fixups,
                                  const MCSubtargetInfo &STI) const;
};

} // end anonymous namespace

uint64_t
SaffronMCCodeEmitter::getMachineOpValue(const MCInst &MI, const MCOperand &MO,
                                        SmallVectorImpl<MCFixup> &Fixups,
                                        const MCSubtargetInfo &STI) const {
  if (MO.isReg())
    return Ctx.getRegisterInfo()->getEncodingValue(MO.getReg());
  if (MO.isImm())
    return static_cast<uint64_t>(MO.getImm());
  // Only imm24 and branch-target operands may be symbolic; they have their
  // own encoder methods. The parser rejects symbols anywhere else.
  Ctx.reportError(MI.getLoc(), "expression not allowed in this operand");
  return 0;
}

uint64_t
SaffronMCCodeEmitter::getImm24OpValue(const MCInst &MI, unsigned OpNo,
                                      SmallVectorImpl<MCFixup> &Fixups,
                                      const MCSubtargetInfo &STI) const {
  const MCOperand &MO = MI.getOperand(OpNo);
  if (MO.isImm())
    return static_cast<uint64_t>(MO.getImm()) & 0xFFFFFF;

  const MCExpr *Expr = MO.getExpr();
  unsigned Kind = Saffron::fixup_saffron_imm24;
  if (const auto *SE = dyn_cast<MCSpecifierExpr>(Expr)) {
    if (SE->getSpecifier() == Saffron::S_LO24)
      Kind = Saffron::fixup_saffron_lo24;
    else if (SE->getSpecifier() == Saffron::S_HI24)
      Kind = Saffron::fixup_saffron_hi24;
  }
  Fixups.push_back(MCFixup::create(Saffron::slotOffset(CurSlot), Expr,
                                   MCFixupKind(Kind), /*PCRel=*/false));
  return 0;
}

uint64_t SaffronMCCodeEmitter::getBranchTargetOpValue(
    const MCInst &MI, unsigned OpNo, SmallVectorImpl<MCFixup> &Fixups,
    const MCSubtargetInfo &STI) const {
  const MCOperand &MO = MI.getOperand(OpNo);
  if (MO.isImm())
    return static_cast<uint64_t>(MO.getImm()) & 0xFFFFFFFF;

  // The target is relative to the start of the bundle, which is also where
  // slot 0 and its target field (bytes 0-3) begin.
  Fixups.push_back(MCFixup::create(0, MO.getExpr(),
                                   MCFixupKind(Saffron::fixup_saffron_pcrel32),
                                   /*PCRel=*/true));
  return 0;
}

void SaffronMCCodeEmitter::encodeInstruction(const MCInst &MI,
                                             SmallVectorImpl<char> &CB,
                                             SmallVectorImpl<MCFixup> &Fixups,
                                             const MCSubtargetInfo &STI) const {
  uint64_t Slots[Saffron::NumSlots];
  for (uint64_t &S : Slots)
    S = Saffron::NopSlot;
  unsigned SlotEn = 0;
  unsigned Pred = 0;

  auto Place = [&](const MCInst &Op) {
    bool IsCtrl = MCII.get(Op.getOpcode()).TSFlags & 1;
    unsigned Slot;
    if (IsCtrl) {
      if (SlotEn & 1) {
        Ctx.reportError(MI.getLoc(), "a bundle has only one control slot");
        return;
      }
      Slot = 0;
    } else {
      if (SlotEn & 1) {
        Ctx.reportError(MI.getLoc(), "the control operation must be the last "
                                     "operation of a bundle");
        return;
      }
      Slot = SlotEn & 8 ? 4 : SlotEn & 4 ? 3 : SlotEn & 2 ? 2 : 1;
      if (Slot > 3) {
        Ctx.reportError(MI.getLoc(), "a bundle has only three ALU slots");
        return;
      }
    }
    CurSlot = Slot;
    Slots[Slot] = getBinaryCodeForInstr(Op, Fixups, STI) & 0x00FFFFFFFFFFFFFFULL;
    SlotEn |= 1u << Slot;
  };

  if (MI.getOpcode() == Saffron::BUNDLE) {
    Pred = MI.getOperand(0).getImm();
    for (unsigned I = 1, E = MI.getNumOperands(); I != E; ++I)
      Place(*MI.getOperand(I).getInst());
  } else {
    Place(MI);
  }
  CurSlot = 1;

  for (uint64_t S : Slots)
    for (unsigned I = 0; I != Saffron::SlotBytes; ++I)
      CB.push_back(static_cast<char>((S >> (8 * I)) & 0xFF));

  uint32_t Header = (SlotEn << Saffron::HdrSlotEnShift) |
                    ((Pred & 0xF) << Saffron::HdrPredShift);
  support::endian::write<uint32_t>(CB, Header, llvm::endianness::little);
}

#include "SaffronGenMCCodeEmitter.inc"

MCCodeEmitter *llvm::createSaffronMCCodeEmitter(const MCInstrInfo &MCII,
                                                MCContext &Ctx) {
  return new SaffronMCCodeEmitter(MCII, Ctx);
}
