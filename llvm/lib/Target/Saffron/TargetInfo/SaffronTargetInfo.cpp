//===-- SaffronTargetInfo.cpp - Saffron target implementation -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "TargetInfo/SaffronTargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"

using namespace llvm;

Target &llvm::getTheSaffronTarget() {
  static Target TheSaffronTarget;
  return TheSaffronTarget;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronTargetInfo() {
  RegisterTarget<Triple::saffron> X(getTheSaffronTarget(), "saffron",
                                    "Saffron 64-bit VLIW", "Saffron");
}
