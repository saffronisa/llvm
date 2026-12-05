//===-- SaffronSubtarget.cpp - Saffron subtarget --------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SaffronSubtarget.h"

#define DEBUG_TYPE "saffron-subtarget"

#define GET_SUBTARGETINFO_TARGET_DESC
#define GET_SUBTARGETINFO_CTOR
#include "SaffronGenSubtargetInfo.inc"

using namespace llvm;

SaffronSubtarget &
SaffronSubtarget::initializeSubtargetDependencies(StringRef CPU,
                                                  StringRef FS) {
  StringRef Name = CPU.empty() ? "generic" : CPU;
  ParseSubtargetFeatures(Name, Name, FS);
  return *this;
}

SaffronSubtarget::SaffronSubtarget(const Triple &TT, StringRef CPU,
                                   StringRef FS, const TargetMachine &TM)
    : SaffronGenSubtargetInfo(TT, CPU, CPU, FS),
      InstrInfo(initializeSubtargetDependencies(CPU, FS)),
      FrameLowering(*this), TLInfo(TM, *this) {}
