//===-- SaffronSelectionDAGInfo.h - Saffron DAG node info -------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_SAFFRONSELECTIONDAGINFO_H
#define LLVM_LIB_TARGET_SAFFRON_SAFFRONSELECTIONDAGINFO_H

#include "llvm/CodeGen/SelectionDAGTargetInfo.h"

#define GET_SDNODE_ENUM
#include "SaffronGenSDNodeInfo.inc"

namespace llvm {

class SaffronSelectionDAGInfo : public SelectionDAGGenTargetInfo {
public:
  SaffronSelectionDAGInfo();
};

} // namespace llvm

#endif
