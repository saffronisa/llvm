//===-- SaffronTargetInfo.h - Saffron target info ---------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TARGET_SAFFRON_TARGETINFO_SAFFRONTARGETINFO_H
#define LLVM_LIB_TARGET_SAFFRON_TARGETINFO_SAFFRONTARGETINFO_H

namespace llvm {

class Target;

Target &getTheSaffronTarget();

} // namespace llvm

#endif // LLVM_LIB_TARGET_SAFFRON_TARGETINFO_SAFFRONTARGETINFO_H
