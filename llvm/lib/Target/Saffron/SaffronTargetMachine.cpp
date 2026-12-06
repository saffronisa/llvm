//===-- SaffronTargetMachine.cpp - Saffron target machine -----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SaffronTargetMachine.h"
#include "Saffron.h"
#include "SaffronMachineFunctionInfo.h"
#include "TargetInfo/SaffronTargetInfo.h"
#include "llvm/CodeGen/Passes.h"
#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"
#include "llvm/CodeGen/TargetPassConfig.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronTarget() {
  RegisterTargetMachine<SaffronTargetMachine> X(getTheSaffronTarget());
  PassRegistry &PR = *PassRegistry::getPassRegistry();
  initializeSaffronAsmPrinterPass(PR);
  initializeSaffronDAGToDAGISelLegacyPass(PR);
  initializeSaffronPacketizerPass(PR);
}

SaffronTargetMachine::SaffronTargetMachine(
    const Target &T, const Triple &TT, StringRef CPU, StringRef FS,
    const TargetOptions &Options, std::optional<Reloc::Model> RM,
    std::optional<CodeModel::Model> CM, CodeGenOptLevel OL, bool JIT)
    : CodeGenTargetMachineImpl(T, TT.computeDataLayout(), TT, CPU, FS,
                               Options, RM.value_or(Reloc::Static),
                               getEffectiveCodeModel(CM, CodeModel::Small),
                               OL),
      TLOF(std::make_unique<TargetLoweringObjectFileELF>()),
      Subtarget(TT, CPU, FS, *this) {
  initAsmInfo();
}

MachineFunctionInfo *SaffronTargetMachine::createMachineFunctionInfo(
    BumpPtrAllocator &Allocator, const Function &F,
    const TargetSubtargetInfo *STI) const {
  return SaffronMachineFunctionInfo::create<SaffronMachineFunctionInfo>(
      Allocator, F, STI);
}

namespace {
class SaffronPassConfig : public TargetPassConfig {
public:
  SaffronPassConfig(SaffronTargetMachine &TM, PassManagerBase &PM)
      : TargetPassConfig(TM, PM) {}

  SaffronTargetMachine &getSaffronTargetMachine() const {
    return getTM<SaffronTargetMachine>();
  }

  void addIRPasses() override {
    addPass(createAtomicExpandLegacyPass());
    TargetPassConfig::addIRPasses();
  }

  bool addInstSelector() override {
    addPass(createSaffronISelDag(getSaffronTargetMachine(), getOptLevel()));
    return false;
  }

  // Last, so that no later pass sees bundles. At -O0 every operation keeps
  // a bundle of its own, which is easier to single-step.
  void addPreEmitPass2() override {
    if (getOptLevel() != CodeGenOptLevel::None)
      addPass(createSaffronPacketizer());
  }
};
} // namespace

TargetPassConfig *SaffronTargetMachine::createPassConfig(PassManagerBase &PM) {
  return new SaffronPassConfig(*this, PM);
}
