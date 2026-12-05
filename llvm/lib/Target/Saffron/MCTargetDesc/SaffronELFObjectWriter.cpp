//===-- SaffronELFObjectWriter.cpp - Saffron ELF writer -------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Relocations are those of docs/abi.md §6. An ALU-slot relocation's r_offset
// is the first byte of its slot (bundle + 7 * slot); the imm24 field starts
// at bit 4 of that byte.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronFixupKinds.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCFixup.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCValue.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

namespace {

class SaffronELFObjectWriter : public MCELFObjectTargetWriter {
public:
  explicit SaffronELFObjectWriter(uint8_t OSABI)
      : MCELFObjectTargetWriter(/*Is64Bit=*/true, OSABI, ELF::EM_SAFFRON,
                                /*HasRelocationAddend=*/true) {}

protected:
  unsigned getRelocType(const MCFixup &Fixup, const MCValue &Target,
                        bool IsPCRel) const override;
};

} // end anonymous namespace

unsigned SaffronELFObjectWriter::getRelocType(const MCFixup &Fixup,
                                              const MCValue &Target,
                                              bool IsPCRel) const {
  switch (unsigned(Fixup.getKind())) {
  case Saffron::fixup_saffron_pcrel32:
    return ELF::R_SAFFRON_PCREL32;
  case Saffron::fixup_saffron_imm24:
    return ELF::R_SAFFRON_IMM24;
  case Saffron::fixup_saffron_lo24:
    return ELF::R_SAFFRON_ABS_LO24;
  case Saffron::fixup_saffron_hi24:
    return ELF::R_SAFFRON_ABS_HI24;
  case FK_Data_4:
    return IsPCRel ? ELF::R_SAFFRON_PCREL_DATA32 : ELF::R_SAFFRON_32;
  case FK_Data_8:
    return IsPCRel ? ELF::R_SAFFRON_PCREL_DATA64 : ELF::R_SAFFRON_64;
  default:
    reportError(Fixup.getLoc(), "unsupported relocation type");
    return ELF::R_SAFFRON_NONE;
  }
}

std::unique_ptr<MCObjectTargetWriter>
llvm::createSaffronELFObjectWriter(uint8_t OSABI) {
  return std::make_unique<SaffronELFObjectWriter>(OSABI);
}
