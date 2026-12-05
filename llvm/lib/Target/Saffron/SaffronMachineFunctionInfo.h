//===-- SaffronMachineFunctionInfo.h - Per-function state -------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_SAFFRONMACHINEFUNCTIONINFO_H
#define LLVM_LIB_TARGET_SAFFRON_SAFFRONMACHINEFUNCTIONINFO_H

#include "llvm/CodeGen/MachineFunction.h"

namespace llvm {

class SaffronMachineFunctionInfo : public MachineFunctionInfo {
  // Fixed stack object at the first variadic argument (all variadic
  // arguments are passed on the stack, docs/abi.md §3.2 rule 6).
  int VarArgsFrameIndex = 0;
  // Virtual register holding the incoming sret pointer, returned in a0.
  Register SRetReturnReg;

public:
  SaffronMachineFunctionInfo(const Function &F,
                             const TargetSubtargetInfo *STI) {}

  MachineFunctionInfo *
  clone(BumpPtrAllocator &Allocator, MachineFunction &DestMF,
        const DenseMap<MachineBasicBlock *, MachineBasicBlock *> &Src2DstMBB)
      const override {
    return DestMF.cloneInfo<SaffronMachineFunctionInfo>(*this);
  }

  int getVarArgsFrameIndex() const { return VarArgsFrameIndex; }
  void setVarArgsFrameIndex(int FI) { VarArgsFrameIndex = FI; }

  Register getSRetReturnReg() const { return SRetReturnReg; }
  void setSRetReturnReg(Register R) { SRetReturnReg = R; }
};

} // namespace llvm

#endif
