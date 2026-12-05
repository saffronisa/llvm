//===-- SaffronSubtarget.h - Saffron subtarget ------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_SAFFRONSUBTARGET_H
#define LLVM_LIB_TARGET_SAFFRON_SAFFRONSUBTARGET_H

#include "SaffronFrameLowering.h"
#include "SaffronISelLowering.h"
#include "SaffronInstrInfo.h"
#include "SaffronSelectionDAGInfo.h"
#include "llvm/CodeGen/TargetSubtargetInfo.h"

#define GET_SUBTARGETINFO_HEADER
#include "SaffronGenSubtargetInfo.inc"

namespace llvm {

class SaffronSubtarget : public SaffronGenSubtargetInfo {
  SaffronInstrInfo InstrInfo;
  SaffronFrameLowering FrameLowering;
  SaffronTargetLowering TLInfo;
  SaffronSelectionDAGInfo TSInfo;

  SaffronSubtarget &initializeSubtargetDependencies(StringRef CPU,
                                                    StringRef FS);

public:
  SaffronSubtarget(const Triple &TT, StringRef CPU, StringRef FS,
                   const TargetMachine &TM);

  void ParseSubtargetFeatures(StringRef CPU, StringRef TuneCPU, StringRef FS);

  const SaffronInstrInfo *getInstrInfo() const override { return &InstrInfo; }
  const SaffronFrameLowering *getFrameLowering() const override {
    return &FrameLowering;
  }
  const SaffronRegisterInfo *getRegisterInfo() const override {
    return &InstrInfo.getRegisterInfo();
  }
  const SaffronTargetLowering *getTargetLowering() const override {
    return &TLInfo;
  }
  const SelectionDAGTargetInfo *getSelectionDAGInfo() const override {
    return &TSInfo;
  }
};

} // namespace llvm

#endif
