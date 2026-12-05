//===--- Saffron.cpp - Implement Saffron target feature support -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "Saffron.h"
#include "clang/Basic/MacroBuilder.h"
#include "llvm/ADT/StringRef.h"

using namespace clang;
using namespace clang::targets;

SaffronTargetInfo::SaffronTargetInfo(const llvm::Triple &Triple,
                                     const TargetOptions &)
    : TargetInfo(Triple) {
  // LP64 (abi.md §1). long double is IEEE double.
  LongWidth = LongAlign = 64;
  PointerWidth = PointerAlign = 64;
  LongDoubleWidth = LongDoubleAlign = 64;
  LongDoubleFormat = &llvm::APFloat::IEEEdouble();
  SizeType = UnsignedLong;
  PtrDiffType = SignedLong;
  IntPtrType = SignedLong;
  IntMaxType = SignedLong;
  Int64Type = SignedLong;
  SuitableAlign = 128;
  // No inline atomics yet: the backend emits __atomic_* libcalls.
  MaxAtomicPromoteWidth = 64;
  MaxAtomicInlineWidth = 0;
  resetDataLayout();
}

void SaffronTargetInfo::getTargetDefines(const LangOptions &Opts,
                                         MacroBuilder &Builder) const {
  Builder.defineMacro("__saffron__");
  Builder.defineMacro("__SAFFRON__");
  Builder.defineMacro("__ELF__");
}

static const char *const GCCRegNames[] = {
    "r0",  "r1",  "r2",  "r3",  "r4",  "r5",  "r6",  "r7",  "r8",  "r9",
    "r10", "r11", "r12", "r13", "r14", "r15", "r16", "r17", "r18", "r19",
    "r20", "r21", "r22", "r23", "r24", "r25", "r26", "r27", "r28", "r29",
    "r30", "r31", "f0",  "f1",  "f2",  "f3",  "f4",  "f5",  "f6",  "f7",
    "f8",  "f9",  "f10", "f11", "f12", "f13", "f14", "f15", "f16", "f17",
    "f18", "f19", "f20", "f21", "f22", "f23", "f24", "f25", "f26", "f27",
    "f28", "f29", "f30", "f31"};

ArrayRef<const char *> SaffronTargetInfo::getGCCRegNames() const {
  return llvm::ArrayRef(GCCRegNames);
}

static const TargetInfo::GCCRegAlias GCCRegAliases[] = {
    {{"zero"}, "r0"}, {{"ra"}, "r1"},  {{"sp"}, "r2"},   {{"a0"}, "r3"},
    {{"a1"}, "r4"},   {{"a2"}, "r5"},  {{"a3"}, "r6"},   {{"a4"}, "r7"},
    {{"a5"}, "r8"},   {{"a6"}, "r9"},  {{"a7"}, "r10"},  {{"t0"}, "r11"},
    {{"t1"}, "r12"},  {{"t2"}, "r13"}, {{"t3"}, "r14"},  {{"t4"}, "r15"},
    {{"t5"}, "r16"},  {{"t6"}, "r17"}, {{"s0", "fp"}, "r18"},
    {{"s1"}, "r19"},  {{"s2"}, "r20"}, {{"s3"}, "r21"},  {{"s4"}, "r22"},
    {{"s5"}, "r23"},  {{"s6"}, "r24"}, {{"s7"}, "r25"},  {{"s8"}, "r26"},
    {{"s9"}, "r27"},  {{"s10"}, "r28"}, {{"s11"}, "r29"}, {{"tp"}, "r30"},
    {{"at"}, "r31"}};

ArrayRef<TargetInfo::GCCRegAlias> SaffronTargetInfo::getGCCRegAliases() const {
  return llvm::ArrayRef(GCCRegAliases);
}

bool SaffronTargetInfo::validateAsmConstraint(
    const char *&Name, TargetInfo::ConstraintInfo &Info) const {
  switch (*Name) {
  case 'f': // FP register
    Info.setAllowsRegister();
    return true;
  case 'I': // signed 24-bit immediate
    Info.setRequiresImmediate(-(1 << 23), (1 << 23) - 1);
    return true;
  default:
    return false;
  }
}
