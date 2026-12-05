//===-- SaffronMCTargetDesc.cpp - Saffron target descriptions -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SaffronMCTargetDesc.h"
#include "SaffronInstPrinter.h"
#include "SaffronMCAsmInfo.h"
#include "TargetInfo/SaffronTargetInfo.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCCodeEmitter.h"
#include "llvm/MC/MCELFStreamer.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCSection.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrAnalysis.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

#define GET_INSTRINFO_MC_DESC
#define ENABLE_INSTR_PREDICATE_VERIFIER
#include "SaffronGenInstrInfo.inc"

#define GET_SUBTARGETINFO_MC_DESC
#include "SaffronGenSubtargetInfo.inc"

#define GET_REGINFO_MC_DESC
#include "SaffronGenRegisterInfo.inc"

using namespace llvm;

static MCInstrInfo *createSaffronMCInstrInfo() {
  MCInstrInfo *X = new MCInstrInfo();
  InitSaffronMCInstrInfo(X);
  return X;
}

static MCRegisterInfo *createSaffronMCRegisterInfo(const Triple &) {
  MCRegisterInfo *X = new MCRegisterInfo();
  InitSaffronMCRegisterInfo(X, Saffron::R1);
  return X;
}

static MCSubtargetInfo *createSaffronMCSubtargetInfo(const Triple &TT,
                                                     StringRef CPU,
                                                     StringRef FS) {
  if (CPU.empty())
    CPU = "generic";
  return createSaffronMCSubtargetInfoImpl(TT, CPU, /*TuneCPU=*/CPU, FS);
}

static MCAsmInfo *createSaffronMCAsmInfo(const MCRegisterInfo &MRI,
                                         const Triple &TT,
                                         const MCTargetOptions &Options) {
  MCAsmInfo *MAI = new SaffronMCAsmInfo(TT, Options);
  // Initial CFA: sp + 0.
  unsigned SP = MRI.getDwarfRegNum(Saffron::R2, true);
  MAI->addInitialFrameState(MCCFIInstruction::cfiDefCfa(nullptr, SP, 0));
  return MAI;
}

static MCInstPrinter *createSaffronMCInstPrinter(const Triple &,
                                                 unsigned SyntaxVariant,
                                                 const MCAsmInfo &MAI,
                                                 const MCInstrInfo &MII,
                                                 const MCRegisterInfo &MRI) {
  if (SyntaxVariant != 0)
    return nullptr;
  return new SaffronInstPrinter(MAI, MII, MRI);
}

namespace {

// Instructions are 32-byte bundles, so any section holding one needs 32-byte
// alignment (the generic ELF default for .text is 4).
class SaffronELFStreamer : public MCELFStreamer {
public:
  using MCELFStreamer::MCELFStreamer;

  void emitInstruction(const MCInst &Inst,
                       const MCSubtargetInfo &STI) override {
    getCurrentSectionOnly()->ensureMinAlignment(Align(32));
    MCELFStreamer::emitInstruction(Inst, STI);
  }
};

class SaffronMCInstrAnalysis : public MCInstrAnalysis {
public:
  explicit SaffronMCInstrAnalysis(const MCInstrInfo *Info)
      : MCInstrAnalysis(Info) {}

  // Control targets are relative to the start of the bundle.
  bool evaluateBranch(const MCInst &Inst, uint64_t Addr, uint64_t Size,
                      uint64_t &Target) const override {
    const MCInstrDesc &Desc = Info->get(Inst.getOpcode());
    if (Desc.getNumOperands() != 1 ||
        Desc.operands()[0].OperandType != MCOI::OPERAND_PCREL ||
        !Inst.getOperand(0).isImm())
      return false;
    Target = Addr + static_cast<int32_t>(Inst.getOperand(0).getImm());
    return true;
  }
};

} // end anonymous namespace

static MCStreamer *createSaffronELFStreamer(const Triple &,
                                            MCContext &Ctx,
                                            std::unique_ptr<MCAsmBackend> &&MAB,
                                            std::unique_ptr<MCObjectWriter> &&OW,
                                            std::unique_ptr<MCCodeEmitter> &&CE) {
  return new SaffronELFStreamer(Ctx, std::move(MAB), std::move(OW),
                                std::move(CE));
}

static MCInstrAnalysis *createSaffronMCInstrAnalysis(const MCInstrInfo *Info) {
  return new SaffronMCInstrAnalysis(Info);
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronTargetMC() {
  Target &T = getTheSaffronTarget();
  TargetRegistry::RegisterMCAsmInfo(T, createSaffronMCAsmInfo);
  TargetRegistry::RegisterMCInstrInfo(T, createSaffronMCInstrInfo);
  TargetRegistry::RegisterMCRegInfo(T, createSaffronMCRegisterInfo);
  TargetRegistry::RegisterMCSubtargetInfo(T, createSaffronMCSubtargetInfo);
  TargetRegistry::RegisterMCCodeEmitter(T, createSaffronMCCodeEmitter);
  TargetRegistry::RegisterMCAsmBackend(T, createSaffronAsmBackend);
  TargetRegistry::RegisterMCInstPrinter(T, createSaffronMCInstPrinter);
  TargetRegistry::RegisterMCInstrAnalysis(T, createSaffronMCInstrAnalysis);
  TargetRegistry::RegisterELFStreamer(T, createSaffronELFStreamer);
}
