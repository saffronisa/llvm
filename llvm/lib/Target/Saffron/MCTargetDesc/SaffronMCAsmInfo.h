//===-- SaffronMCAsmInfo.h - Saffron asm properties -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_MCTARGETDESC_SAFFRONMCASMINFO_H
#define LLVM_LIB_TARGET_SAFFRON_MCTARGETDESC_SAFFRONMCASMINFO_H

#include "llvm/MC/MCAsmInfoELF.h"

namespace llvm {
class Triple;

class SaffronMCAsmInfo : public MCAsmInfoELF {
  void anchor() override;

public:
  explicit SaffronMCAsmInfo(const Triple &TT, const MCTargetOptions &Options);
  void printSpecifierExpr(raw_ostream &OS,
                          const MCSpecifierExpr &Expr) const override;
};

} // namespace llvm

#endif
