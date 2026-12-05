//===-- SaffronDisassembler.cpp - Disassembler for Saffron ----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Decodes one 32-byte bundle at a time. A bundle with a single active slot
// and no predicate decodes to that operation. Anything else becomes a BUNDLE
// MCInst (see SaffronInstPrinter.cpp) whose sub-instructions are the active
// slots in execution order: slots 1, 2, 3, then slot 0.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronBaseInfo.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "TargetInfo/SaffronTargetInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCDecoder.h"
#include "llvm/MC/MCDecoderOps.h"
#include "llvm/MC/MCDisassembler/MCDisassembler.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/MathExtras.h"

#define DEBUG_TYPE "saffron-disassembler"

using namespace llvm;
using namespace llvm::MCD;

typedef MCDisassembler::DecodeStatus DecodeStatus;

namespace {

class SaffronDisassembler : public MCDisassembler {
public:
  SaffronDisassembler(const MCSubtargetInfo &STI, MCContext &Ctx)
      : MCDisassembler(STI, Ctx) {}

  DecodeStatus getInstruction(MCInst &MI, uint64_t &Size,
                              ArrayRef<uint8_t> Bytes, uint64_t Address,
                              raw_ostream &CStream) const override;
};

} // end anonymous namespace

static MCDisassembler *createSaffronDisassembler(const Target &,
                                                 const MCSubtargetInfo &STI,
                                                 MCContext &Ctx) {
  return new SaffronDisassembler(STI, Ctx);
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronDisassembler() {
  TargetRegistry::RegisterMCDisassembler(getTheSaffronTarget(),
                                         createSaffronDisassembler);
}

static DecodeStatus DecodeGPRRegisterClass(MCInst &MI, unsigned RegNo,
                                           uint64_t,
                                           const MCDisassembler *) {
  if (RegNo > 31)
    return MCDisassembler::Fail;
  MI.addOperand(MCOperand::createReg(Saffron::R0 + RegNo));
  return MCDisassembler::Success;
}

static DecodeStatus DecodeFPRRegisterClass(MCInst &MI, unsigned RegNo,
                                           uint64_t,
                                           const MCDisassembler *) {
  if (RegNo > 31)
    return MCDisassembler::Fail;
  MI.addOperand(MCOperand::createReg(Saffron::F0 + RegNo));
  return MCDisassembler::Success;
}

static DecodeStatus decodeSImm24(MCInst &MI, uint64_t Imm, uint64_t,
                                 const MCDisassembler *) {
  MI.addOperand(MCOperand::createImm(SignExtend64<24>(Imm)));
  return MCDisassembler::Success;
}

static DecodeStatus decodeUImm24(MCInst &MI, uint64_t Imm, uint64_t,
                                 const MCDisassembler *) {
  MI.addOperand(MCOperand::createImm(Imm));
  return MCDisassembler::Success;
}

static DecodeStatus decodeBranchTarget(MCInst &MI, uint64_t Imm,
                                       uint64_t Address,
                                       const MCDisassembler *Decoder) {
  int64_t Off = SignExtend64<32>(Imm);
  if (!Decoder->tryAddingSymbolicOperand(MI, Address + Off, Address,
                                         /*IsBranch=*/true, /*Offset=*/0,
                                         /*OpSize=*/4, /*InstSize=*/32))
    MI.addOperand(MCOperand::createImm(Off));
  return MCDisassembler::Success;
}

#include "SaffronGenDisassemblerTables.inc"

static uint64_t readLE(ArrayRef<uint8_t> Bytes, unsigned Off, unsigned N) {
  uint64_t V = 0;
  for (unsigned I = 0; I != N; ++I)
    V |= uint64_t(Bytes[Off + I]) << (8 * I);
  return V;
}

DecodeStatus SaffronDisassembler::getInstruction(MCInst &MI, uint64_t &Size,
                                                 ArrayRef<uint8_t> Bytes,
                                                 uint64_t Address,
                                                 raw_ostream &) const {
  if (Bytes.size() < Saffron::BundleBytes) {
    Size = Bytes.size();
    return Fail;
  }
  Size = Saffron::BundleBytes;

  uint32_t Header = readLE(Bytes, Saffron::HeaderOffset, 4);
  unsigned SlotEn = (Header >> Saffron::HdrSlotEnShift) & 0xF;
  unsigned Pred = (Header >> Saffron::HdrPredShift) & 0xF;
  if (SlotEn == 0)
    return Fail;

  static const unsigned Order[] = {1, 2, 3, 0};
  SmallVector<MCInst *, 4> Ops;
  for (unsigned Slot : Order) {
    if (!(SlotEn & (1u << Slot)))
      continue;
    uint64_t Insn = readLE(Bytes, Saffron::slotOffset(Slot), 7);
    MCInst *Op = getContext().createMCInst();
    DecodeStatus S =
        decodeInstruction(Slot == 0 ? DecoderTableCtrl56 : DecoderTableAlu56,
                          *Op, Insn, Address, this, STI);
    if (S == Fail)
      return Fail;
    Ops.push_back(Op);
  }

  if (Ops.size() == 1 && Pred == 0) {
    MI = *Ops.front();
    return Success;
  }

  MI.clear();
  MI.setOpcode(Saffron::BUNDLE);
  MI.addOperand(MCOperand::createImm(Pred));
  for (MCInst *Op : Ops)
    MI.addOperand(MCOperand::createInst(Op));
  return Success;
}
