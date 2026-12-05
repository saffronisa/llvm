//===- Saffron.cpp - Saffron ABI lowering ---------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// docs/abi.md §3.2-3.3 of the Saffron repository. The backend assigns
// registers; this file decides how C types reach it:
//   - integers narrower than 64 bits are extended according to their type;
//   - aggregates of at most 16 bytes become one or two i64 words (i128 if
//     16-byte aligned), or one or two doubles when the struct is exactly
//     that and enough f registers are free;
//   - larger aggregates are passed by reference (caller copy) and returned
//     through a hidden sret pointer;
//   - va_arg reads 8-byte slots from a char * va_list.
//
//===----------------------------------------------------------------------===//

#include "ABIInfoImpl.h"
#include "TargetInfo.h"

using namespace clang;
using namespace clang::CodeGen;

namespace {

class SaffronABIInfo : public DefaultABIInfo {
  static constexpr unsigned NumArgFPRs = 8;

  // Number of doubles (1 or 2) if Ty is a C struct of exactly one or two
  // double members, else 0.
  unsigned getDoubleStructCount(QualType Ty) const;
  ABIArgInfo classifyAggregate(QualType Ty, unsigned &FreeFPRs,
                               bool IsReturn) const;

public:
  SaffronABIInfo(CodeGenTypes &CGT) : DefaultABIInfo(CGT) {}

  ABIArgInfo classifyArgumentType(QualType Ty, unsigned &FreeFPRs,
                                  bool IsNamed) const;
  ABIArgInfo classifyReturnType(QualType Ty) const;

  void computeInfo(CGFunctionInfo &FI) const override {
    if (!getCXXABI().classifyReturnType(FI))
      FI.getReturnInfo() = classifyReturnType(FI.getReturnType());
    unsigned FreeFPRs = NumArgFPRs;
    unsigned NumRequired = FI.getNumRequiredArgs();
    unsigned Idx = 0;
    for (auto &Arg : FI.arguments())
      Arg.info = classifyArgumentType(Arg.type, FreeFPRs, Idx++ < NumRequired);
  }

  RValue EmitVAArg(CodeGenFunction &CGF, Address VAListAddr, QualType Ty,
                   AggValueSlot Slot) const override {
    TypeInfoChars TInfo = getContext().getTypeInfoInChars(Ty);
    bool IsIndirect = isAggregateTypeForABI(Ty) &&
                      TInfo.Width > CharUnits::fromQuantity(16);
    return emitVoidPtrVAArg(CGF, VAListAddr, Ty, IsIndirect, TInfo,
                            CharUnits::fromQuantity(8),
                            /*AllowHigherAlign=*/true, Slot);
  }
};

unsigned SaffronABIInfo::getDoubleStructCount(QualType Ty) const {
  const RecordType *RT = Ty->getAsCanonical<RecordType>();
  if (!RT)
    return 0;
  const RecordDecl *RD = RT->getDecl()->getDefinitionOrSelf();
  if (RD->isUnion())
    return 0;
  if (const auto *CXXRD = dyn_cast<CXXRecordDecl>(RD))
    if (CXXRD->getNumBases() || CXXRD->isDynamicClass())
      return 0;
  unsigned N = 0;
  for (const FieldDecl *FD : RD->fields()) {
    if (FD->isBitField())
      return 0;
    const auto *BT = FD->getType().getCanonicalType()->getAs<BuiltinType>();
    if (!BT || (BT->getKind() != BuiltinType::Double &&
                BT->getKind() != BuiltinType::LongDouble))
      return 0;
    if (++N > 2)
      return 0;
  }
  return getContext().getTypeSize(Ty) == N * 64 ? N : 0;
}

ABIArgInfo SaffronABIInfo::classifyAggregate(QualType Ty, unsigned &FreeFPRs,
                                             bool IsReturn) const {
  uint64_t Size = getContext().getTypeSize(Ty);
  llvm::LLVMContext &Ctx = getVMContext();

  if (unsigned N = getDoubleStructCount(Ty)) {
    if (IsReturn || N <= FreeFPRs) {
      if (!IsReturn)
        FreeFPRs -= N;
      llvm::Type *D = llvm::Type::getDoubleTy(Ctx);
      if (N == 1)
        return ABIArgInfo::getDirect(D);
      return ABIArgInfo::getDirect(llvm::StructType::get(Ctx, {D, D}));
    }
  }

  llvm::Type *I64 = llvm::Type::getInt64Ty(Ctx);
  if (Size <= 64)
    return ABIArgInfo::getDirect(I64);
  if (getContext().getTypeAlign(Ty) >= 128)
    return ABIArgInfo::getDirect(llvm::Type::getInt128Ty(Ctx));
  return ABIArgInfo::getDirect(llvm::ArrayType::get(I64, 2));
}

ABIArgInfo SaffronABIInfo::classifyArgumentType(QualType Ty,
                                                unsigned &FreeFPRs,
                                                bool IsNamed) const {
  Ty = useFirstFieldIfTransparentUnion(Ty);

  if (isAggregateTypeForABI(Ty)) {
    if (CGCXXABI::RecordArgABI RAA = getRecordArgABI(Ty, getCXXABI()))
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                     RAA == CGCXXABI::RAA_DirectInMemory);
    if (isEmptyRecord(getContext(), Ty, true))
      return ABIArgInfo::getIgnore();
    if (getContext().getTypeSize(Ty) > 128)
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                     /*ByVal=*/false);
    unsigned NoFPRs = 0;
    return classifyAggregate(Ty, IsNamed ? FreeFPRs : NoFPRs,
                             /*IsReturn=*/false);
  }

  if (const auto *ED = Ty->getAsEnumDecl())
    Ty = ED->getIntegerType();

  if (const auto *EIT = Ty->getAs<BitIntType>())
    if (EIT->getNumBits() > 128)
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace(),
                                     /*ByVal=*/false);

  if (IsNamed && Ty->isRealFloatingType() &&
      getContext().getTypeSize(Ty) == 64 && FreeFPRs)
    --FreeFPRs;

  if (Ty->isIntegralOrEnumerationType() && getContext().getTypeSize(Ty) < 64)
    return ABIArgInfo::getExtend(Ty);

  return ABIArgInfo::getDirect();
}

ABIArgInfo SaffronABIInfo::classifyReturnType(QualType Ty) const {
  if (Ty->isVoidType())
    return ABIArgInfo::getIgnore();

  if (isAggregateTypeForABI(Ty)) {
    if (isEmptyRecord(getContext(), Ty, true))
      return ABIArgInfo::getIgnore();
    if (getContext().getTypeSize(Ty) > 128)
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace());
    unsigned Unused = 0;
    return classifyAggregate(Ty, Unused, /*IsReturn=*/true);
  }

  if (const auto *ED = Ty->getAsEnumDecl())
    Ty = ED->getIntegerType();

  if (const auto *EIT = Ty->getAs<BitIntType>())
    if (EIT->getNumBits() > 128)
      return getNaturalAlignIndirect(Ty, getDataLayout().getAllocaAddrSpace());

  if (Ty->isIntegralOrEnumerationType() && getContext().getTypeSize(Ty) < 64)
    return ABIArgInfo::getExtend(Ty);

  return ABIArgInfo::getDirect();
}

class SaffronTargetCodeGenInfo : public TargetCodeGenInfo {
public:
  SaffronTargetCodeGenInfo(CodeGenTypes &CGT)
      : TargetCodeGenInfo(std::make_unique<SaffronABIInfo>(CGT)) {}
};

} // namespace

std::unique_ptr<TargetCodeGenInfo>
CodeGen::createSaffronTargetCodeGenInfo(CodeGenModule &CGM) {
  return std::make_unique<SaffronTargetCodeGenInfo>(CGM.getTypes());
}
