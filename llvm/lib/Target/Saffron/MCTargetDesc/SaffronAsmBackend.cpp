//===-- SaffronAsmBackend.cpp - Saffron assembler backend -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronBaseInfo.h"
#include "MCTargetDesc/SaffronFixupKinds.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCAssembler.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCValue.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

namespace {

class SaffronAsmBackend : public MCAsmBackend {
  uint8_t OSABI;

public:
  explicit SaffronAsmBackend(uint8_t OSABI)
      : MCAsmBackend(llvm::endianness::little), OSABI(OSABI) {}

  std::unique_ptr<MCObjectTargetWriter>
  createObjectTargetWriter() const override {
    return createSaffronELFObjectWriter(OSABI);
  }

  MCFixupKindInfo getFixupKindInfo(MCFixupKind Kind) const override;

  void applyFixup(const MCFragment &F, const MCFixup &Fixup,
                  const MCValue &Target, uint8_t *Data, uint64_t Value,
                  bool IsResolved) override;

  bool writeNopData(raw_ostream &OS, uint64_t Count,
                    const MCSubtargetInfo *STI) const override;
};

} // end anonymous namespace

MCFixupKindInfo SaffronAsmBackend::getFixupKindInfo(MCFixupKind Kind) const {
  // Offsets are relative to the fixup's byte offset: the bundle start for
  // the control target, the slot start for imm24 fields.
  static const MCFixupKindInfo Infos[Saffron::NumTargetFixupKinds] = {
      // Name                   Offset Size Flags
      {"fixup_saffron_pcrel32", 0, 32, 0},
      {"fixup_saffron_imm24", Saffron::Imm24Shift, 24, 0},
      {"fixup_saffron_lo24", Saffron::Imm24Shift, 24, 0},
      {"fixup_saffron_hi24", Saffron::Imm24Shift, 24, 0},
  };
  if (Kind < FirstTargetFixupKind)
    return MCAsmBackend::getFixupKindInfo(Kind);
  assert(unsigned(Kind - FirstTargetFixupKind) < Saffron::NumTargetFixupKinds &&
         "Invalid kind!");
  return Infos[Kind - FirstTargetFixupKind];
}

static void writeLE(uint8_t *Data, uint64_t Value, unsigned Bytes) {
  for (unsigned I = 0; I != Bytes; ++I)
    Data[I] |= uint8_t(Value >> (8 * I));
}

void SaffronAsmBackend::applyFixup(const MCFragment &F, const MCFixup &Fixup,
                                   const MCValue &Target, uint8_t *Data,
                                   uint64_t Value, bool IsResolved) {
  if (!IsResolved)
    Asm->getWriter().recordRelocation(F, Fixup, Target, Value);

  MCContext &Ctx = getContext();
  int64_t SVal = static_cast<int64_t>(Value);
  switch (unsigned(Fixup.getKind())) {
  case FK_Data_1:
    writeLE(Data, Value, 1);
    return;
  case FK_Data_2:
    writeLE(Data, Value, 2);
    return;
  case FK_Data_4:
    writeLE(Data, Value, 4);
    return;
  case FK_Data_8:
    writeLE(Data, Value, 8);
    return;
  case Saffron::fixup_saffron_pcrel32:
    if (IsResolved && !isInt<32>(SVal))
      Ctx.reportError(Fixup.getLoc(), "branch target out of range");
    if (IsResolved && (SVal % Saffron::BundleBytes) != 0)
      Ctx.reportError(Fixup.getLoc(),
                      "branch target is not a multiple of 32 bytes");
    writeLE(Data, Value & 0xFFFFFFFF, 4);
    return;
  case Saffron::fixup_saffron_imm24:
    if (IsResolved && !isInt<24>(SVal))
      Ctx.reportError(Fixup.getLoc(), "immediate out of range for imm24");
    writeLE(Data, (Value & 0xFFFFFF) << Saffron::Imm24Shift, 4);
    return;
  case Saffron::fixup_saffron_lo24:
    writeLE(Data, (Value & 0xFFFFFF) << Saffron::Imm24Shift, 4);
    return;
  case Saffron::fixup_saffron_hi24:
    writeLE(Data, ((Value >> 24) & 0xFFFFFF) << Saffron::Imm24Shift, 4);
    return;
  default:
    llvm_unreachable("unknown fixup kind");
  }
}

// Padding in code is filled with "nop" bundles (as vasm encodes NOP: a
// control NOP in slot 0, NOPs in the ALU slots, SLOT_EN = slot 0). Bytes
// that do not make up a whole bundle are zero.
bool SaffronAsmBackend::writeNopData(raw_ostream &OS, uint64_t Count,
                                     const MCSubtargetInfo *STI) const {
  OS.write_zeros(Count % Saffron::BundleBytes);
  for (uint64_t N = Count / Saffron::BundleBytes; N; --N) {
    for (unsigned S = 0; S != Saffron::NumSlots; ++S)
      for (unsigned I = 0; I != Saffron::SlotBytes; ++I)
        OS << char((Saffron::NopSlot >> (8 * I)) & 0xFF);
    uint32_t Header = 1u << Saffron::HdrSlotEnShift;
    for (unsigned I = 0; I != 4; ++I)
      OS << char((Header >> (8 * I)) & 0xFF);
  }
  return true;
}

MCAsmBackend *llvm::createSaffronAsmBackend(const Target &T,
                                            const MCSubtargetInfo &STI,
                                            const MCRegisterInfo &MRI,
                                            const MCTargetOptions &Options) {
  uint8_t OSABI =
      MCELFObjectTargetWriter::getOSABI(STI.getTargetTriple().getOS());
  return new SaffronAsmBackend(OSABI);
}
