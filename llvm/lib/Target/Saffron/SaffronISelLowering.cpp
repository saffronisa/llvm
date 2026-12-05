//===-- SaffronISelLowering.cpp - Saffron DAG lowering --------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Lowering to Saffron DAG nodes: the calling convention of docs/abi.md §3,
// compare-and-branch through FLAGS, and absolute addresses (code model
// small: LDIU %lo24 + LDIUH %hi24).
//
//===----------------------------------------------------------------------===//

#include "SaffronISelLowering.h"
#include "MCTargetDesc/SaffronBaseInfo.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "SaffronMachineFunctionInfo.h"
#include "SaffronSubtarget.h"
#include "llvm/CodeGen/CallingConvLower.h"
#include "llvm/CodeGen/MachineFrameInfo.h"
#include "llvm/CodeGen/MachineInstrBuilder.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/IR/Function.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "saffron-lower"

SaffronTargetLowering::SaffronTargetLowering(const TargetMachine &TM,
                                             const SaffronSubtarget &STI)
    : TargetLowering(TM, STI), Subtarget(STI) {
  addRegisterClass(MVT::i64, &Saffron::GPRRegClass);
  addRegisterClass(MVT::f64, &Saffron::FPRRegClass);
  computeRegisterProperties(STI.getRegisterInfo());

  setStackPointerRegisterToSaveRestore(Saffron::R2);
  setBooleanContents(ZeroOrOneBooleanContent);
  setSchedulingPreference(Sched::Source);
  setMinFunctionAlignment(Align(32));
  setPrefFunctionAlignment(Align(32));
  // No atomic instructions besides CAS yet: use __atomic_* libcalls.
  setMaxAtomicSizeInBitsSupported(0);

  for (MVT VT : MVT::integer_valuetypes())
    for (auto Ext : {ISD::EXTLOAD, ISD::SEXTLOAD, ISD::ZEXTLOAD})
      setLoadExtAction(Ext, VT, MVT::i1, Promote);
  setLoadExtAction(ISD::EXTLOAD, MVT::f64, MVT::f32, Expand);
  setTruncStoreAction(MVT::f64, MVT::f32, Expand);

  setOperationAction({ISD::GlobalAddress, ISD::ExternalSymbol,
                      ISD::ConstantPool, ISD::JumpTable, ISD::BlockAddress},
                     MVT::i64, Custom);
  // ConstantFP stays legal and is built in SaffronDAGToDAGISel::Select.

  setOperationAction({ISD::SETCC, ISD::SELECT_CC, ISD::BR_CC},
                     {MVT::i64, MVT::f64}, Custom);
  setOperationAction(ISD::SELECT, {MVT::i64, MVT::f64}, Expand);
  setOperationAction({ISD::BRCOND, ISD::BR_JT}, MVT::Other, Expand);

  setOperationAction(ISD::VASTART, MVT::Other, Custom);
  setOperationAction({ISD::FRAMEADDR, ISD::RETURNADDR}, MVT::i64, Custom);
  setOperationAction({ISD::VAARG, ISD::VACOPY, ISD::VAEND}, MVT::Other,
                     Expand);
  setOperationAction({ISD::STACKSAVE, ISD::STACKRESTORE}, MVT::Other, Expand);
  setOperationAction(ISD::DYNAMIC_STACKALLOC, MVT::i64, Expand);

  setOperationAction({ISD::SDIVREM, ISD::UDIVREM, ISD::SMUL_LOHI,
                      ISD::UMUL_LOHI, ISD::CTPOP, ISD::CTLZ_ZERO_UNDEF,
                      ISD::CTTZ_ZERO_UNDEF, ISD::SHL_PARTS, ISD::SRA_PARTS,
                      ISD::SRL_PARTS},
                     MVT::i64, Expand);
  setOperationAction(ISD::SIGN_EXTEND_INREG,
                     {MVT::i1, MVT::i8, MVT::i16, MVT::i32}, Expand);

  // f64 has add/sub/mul/div, conversions to and from int64 and compares.
  setOperationAction(
      {ISD::FREM,       ISD::FMA,       ISD::FNEG,      ISD::FABS,
       ISD::FCOPYSIGN,  ISD::FSQRT,     ISD::FSIN,      ISD::FCOS,
       ISD::FSINCOS,    ISD::FPOW,      ISD::FEXP,      ISD::FEXP2,
       ISD::FLOG,       ISD::FLOG2,     ISD::FLOG10,    ISD::FCEIL,
       ISD::FFLOOR,     ISD::FTRUNC,    ISD::FRINT,     ISD::FNEARBYINT,
       ISD::FROUND,     ISD::FROUNDEVEN, ISD::FMINNUM,  ISD::FMAXNUM,
       ISD::FMINIMUM,   ISD::FMAXIMUM,  ISD::FP16_TO_FP, ISD::FP_TO_FP16,
       ISD::LROUND,     ISD::LLROUND,   ISD::LRINT,     ISD::LLRINT},
      MVT::f64, Expand);
  setOperationAction({ISD::UINT_TO_FP, ISD::FP_TO_UINT}, MVT::i64, Expand);
}

//===----------------------------------------------------------------------===//
// Calling convention (docs/abi.md §3.2, §3.3)
//===----------------------------------------------------------------------===//

static const MCPhysReg ArgGPRs[] = {Saffron::R3, Saffron::R4, Saffron::R5,
                                    Saffron::R6, Saffron::R7, Saffron::R8,
                                    Saffron::R9, Saffron::R10};
static const MCPhysReg ArgFPRs[] = {Saffron::F0, Saffron::F1, Saffron::F2,
                                    Saffron::F3, Saffron::F4, Saffron::F5,
                                    Saffron::F6, Saffron::F7};
static const MCPhysReg RetGPRs[] = {Saffron::R3, Saffron::R4};
static const MCPhysReg RetFPRs[] = {Saffron::F0, Saffron::F1};

static void promoteToI64(MVT &LocVT, CCValAssign::LocInfo &LocInfo,
                         ISD::ArgFlagsTy Flags) {
  if (LocVT.isInteger() && LocVT.getSizeInBits() < 64) {
    LocVT = MVT::i64;
    LocInfo = Flags.isSExt()   ? CCValAssign::SExt
              : Flags.isZExt() ? CCValAssign::ZExt
                               : CCValAssign::AExt;
  }
}

static bool CC_Saffron(unsigned ValNo, MVT ValVT, MVT LocVT,
                       CCValAssign::LocInfo LocInfo, ISD::ArgFlagsTy Flags,
                       Type *OrigTy, CCState &State) {
  if (Flags.isByVal())
    report_fatal_error("Saffron: byval arguments are not supported; "
                       "pass large aggregates by reference");
  promoteToI64(LocVT, LocInfo, Flags);

  // 128-bit scalars split into two i64 halves: an even/odd register pair
  // (a0/a1, a2/a3, ...) or, failing that, a 16-byte-aligned stack slot.
  bool Pair128 = Flags.isSplit() && Flags.getNonZeroOrigAlign() >= Align(16);

  if (!Flags.isVarArg()) {
    if (LocVT == MVT::f64) {
      if (MCRegister Reg = State.AllocateReg(ArgFPRs)) {
        State.addLoc(CCValAssign::getReg(ValNo, ValVT, Reg, LocVT, LocInfo));
        return false;
      }
    } else if (LocVT == MVT::i64) {
      if (Pair128) {
        unsigned Free = State.getFirstUnallocated(ArgGPRs);
        if (Free % 2 && Free < std::size(ArgGPRs))
          State.AllocateReg(ArgGPRs[Free++]);
        if (Free + 1 >= std::size(ArgGPRs)) // both halves go on the stack
          while (State.AllocateReg(ArgGPRs))
            ;
      }
      if (MCRegister Reg = State.AllocateReg(ArgGPRs)) {
        State.addLoc(CCValAssign::getReg(ValNo, ValVT, Reg, LocVT, LocInfo));
        return false;
      }
    } else {
      return true;
    }
  }

  // Stack: 8-byte slots, 16-byte aligned for 128-bit values. Variadic
  // arguments always come here (rule 6).
  unsigned Offset = State.AllocateStack(8, Pair128 ? Align(16) : Align(8));
  State.addLoc(CCValAssign::getMem(ValNo, ValVT, Offset, LocVT, LocInfo));
  return false;
}

static bool RetCC_Saffron(unsigned ValNo, MVT ValVT, MVT LocVT,
                          CCValAssign::LocInfo LocInfo, ISD::ArgFlagsTy Flags,
                          Type *OrigTy, CCState &State) {
  promoteToI64(LocVT, LocInfo, Flags);
  MCRegister Reg;
  if (LocVT == MVT::f64)
    Reg = State.AllocateReg(RetFPRs);
  else if (LocVT == MVT::i64)
    Reg = State.AllocateReg(RetGPRs);
  if (!Reg)
    return true; // returned in memory (sret demotion)
  State.addLoc(CCValAssign::getReg(ValNo, ValVT, Reg, LocVT, LocInfo));
  return false;
}

// Apply the location's extension to an outgoing value.
static SDValue convertToLoc(SDValue V, const CCValAssign &VA, const SDLoc &DL,
                            SelectionDAG &DAG) {
  switch (VA.getLocInfo()) {
  case CCValAssign::Full:
    return V;
  case CCValAssign::SExt:
    return DAG.getNode(ISD::SIGN_EXTEND, DL, VA.getLocVT(), V);
  case CCValAssign::ZExt:
    return DAG.getNode(ISD::ZERO_EXTEND, DL, VA.getLocVT(), V);
  case CCValAssign::AExt:
    return DAG.getNode(ISD::ANY_EXTEND, DL, VA.getLocVT(), V);
  default:
    llvm_unreachable("unexpected location info");
  }
}

// Undo the location's extension on an incoming value.
static SDValue convertFromLoc(SDValue V, const CCValAssign &VA,
                              const SDLoc &DL, SelectionDAG &DAG) {
  switch (VA.getLocInfo()) {
  case CCValAssign::Full:
    return V;
  case CCValAssign::SExt:
    V = DAG.getNode(ISD::AssertSext, DL, VA.getLocVT(), V,
                    DAG.getValueType(VA.getValVT()));
    break;
  case CCValAssign::ZExt:
    V = DAG.getNode(ISD::AssertZext, DL, VA.getLocVT(), V,
                    DAG.getValueType(VA.getValVT()));
    break;
  case CCValAssign::AExt:
    break;
  default:
    llvm_unreachable("unexpected location info");
  }
  return DAG.getNode(ISD::TRUNCATE, DL, VA.getValVT(), V);
}

SDValue SaffronTargetLowering::LowerFormalArguments(
    SDValue Chain, CallingConv::ID CallConv, bool IsVarArg,
    const SmallVectorImpl<ISD::InputArg> &Ins, const SDLoc &DL,
    SelectionDAG &DAG, SmallVectorImpl<SDValue> &InVals) const {
  MachineFunction &MF = DAG.getMachineFunction();
  MachineFrameInfo &MFI = MF.getFrameInfo();
  MachineRegisterInfo &MRI = MF.getRegInfo();
  auto *FuncInfo = MF.getInfo<SaffronMachineFunctionInfo>();

  SmallVector<CCValAssign, 16> ArgLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, ArgLocs, *DAG.getContext());
  CCInfo.AnalyzeFormalArguments(Ins, CC_Saffron);

  for (unsigned I = 0, E = ArgLocs.size(); I != E; ++I) {
    const CCValAssign &VA = ArgLocs[I];
    SDValue Val;
    if (VA.isRegLoc()) {
      const TargetRegisterClass *RC = VA.getLocVT() == MVT::f64
                                          ? &Saffron::FPRRegClass
                                          : &Saffron::GPRRegClass;
      Register VReg = MRI.createVirtualRegister(RC);
      MRI.addLiveIn(VA.getLocReg(), VReg);
      Val = DAG.getCopyFromReg(Chain, DL, VReg, VA.getLocVT());
    } else {
      int FI = MFI.CreateFixedObject(8, VA.getLocMemOffset(),
                                     /*IsImmutable=*/true);
      SDValue FIN = DAG.getFrameIndex(FI, MVT::i64);
      Val = DAG.getLoad(VA.getLocVT(), DL, Chain, FIN,
                        MachinePointerInfo::getFixedStack(MF, FI));
    }
    InVals.push_back(convertFromLoc(Val, VA, DL, DAG));
  }

  for (unsigned I = 0, E = Ins.size(); I != E; ++I) {
    if (!Ins[I].Flags.isSRet())
      continue;
    Register Reg = FuncInfo->getSRetReturnReg();
    if (!Reg) {
      Reg = MRI.createVirtualRegister(&Saffron::GPRRegClass);
      FuncInfo->setSRetReturnReg(Reg);
    }
    SDValue Copy = DAG.getCopyToReg(DAG.getEntryNode(), DL, Reg, InVals[I]);
    Chain = DAG.getNode(ISD::TokenFactor, DL, MVT::Other, Copy, Chain);
    break;
  }

  if (IsVarArg)
    FuncInfo->setVarArgsFrameIndex(
        MFI.CreateFixedObject(8, CCInfo.getStackSize(), /*IsImmutable=*/true));

  return Chain;
}

SDValue SaffronTargetLowering::LowerCall(CallLoweringInfo &CLI,
                                         SmallVectorImpl<SDValue> &InVals) const {
  SelectionDAG &DAG = CLI.DAG;
  SDLoc &DL = CLI.DL;
  SmallVectorImpl<ISD::OutputArg> &Outs = CLI.Outs;
  SmallVectorImpl<SDValue> &OutVals = CLI.OutVals;
  SmallVectorImpl<ISD::InputArg> &Ins = CLI.Ins;
  SDValue Chain = CLI.Chain;
  SDValue Callee = CLI.Callee;
  MachineFunction &MF = DAG.getMachineFunction();
  CLI.IsTailCall = false;

  SmallVector<CCValAssign, 16> ArgLocs;
  CCState CCInfo(CLI.CallConv, CLI.IsVarArg, MF, ArgLocs, *DAG.getContext());
  CCInfo.AnalyzeCallOperands(Outs, CC_Saffron);
  unsigned NumBytes = alignTo(CCInfo.getStackSize(), 16);

  Chain = DAG.getCALLSEQ_START(Chain, NumBytes, 0, DL);

  SmallVector<std::pair<Register, SDValue>, 8> RegsToPass;
  SmallVector<SDValue, 8> MemOps;
  SDValue StackPtr;
  for (unsigned I = 0, E = ArgLocs.size(); I != E; ++I) {
    const CCValAssign &VA = ArgLocs[I];
    SDValue Arg = convertToLoc(OutVals[I], VA, DL, DAG);
    if (VA.isRegLoc()) {
      RegsToPass.push_back({VA.getLocReg(), Arg});
      continue;
    }
    if (!StackPtr)
      StackPtr = DAG.getCopyFromReg(Chain, DL, Saffron::R2, MVT::i64);
    unsigned Off = VA.getLocMemOffset();
    SDValue Addr = DAG.getNode(ISD::ADD, DL, MVT::i64, StackPtr,
                               DAG.getIntPtrConstant(Off, DL));
    MemOps.push_back(DAG.getStore(Chain, DL, Arg, Addr,
                                  MachinePointerInfo::getStack(MF, Off)));
  }
  if (!MemOps.empty())
    Chain = DAG.getNode(ISD::TokenFactor, DL, MVT::Other, MemOps);

  SDValue Glue;
  for (auto &[Reg, Val] : RegsToPass) {
    Chain = DAG.getCopyToReg(Chain, DL, Reg, Val, Glue);
    Glue = Chain.getValue(1);
  }

  if (auto *G = dyn_cast<GlobalAddressSDNode>(Callee))
    Callee = DAG.getTargetGlobalAddress(G->getGlobal(), DL, MVT::i64,
                                        G->getOffset());
  else if (auto *S = dyn_cast<ExternalSymbolSDNode>(Callee))
    Callee = DAG.getTargetExternalSymbol(S->getSymbol(), MVT::i64);

  SmallVector<SDValue, 12> Ops = {Chain, Callee};
  for (auto &[Reg, Val] : RegsToPass)
    Ops.push_back(DAG.getRegister(Reg, Val.getValueType()));
  const TargetRegisterInfo *TRI = Subtarget.getRegisterInfo();
  Ops.push_back(DAG.getRegisterMask(TRI->getCallPreservedMask(MF, CLI.CallConv)));
  if (Glue)
    Ops.push_back(Glue);

  Chain = DAG.getNode(SaffronISD::CALL, DL, {MVT::Other, MVT::Glue}, Ops);
  Glue = Chain.getValue(1);
  Chain = DAG.getCALLSEQ_END(Chain, NumBytes, 0, Glue, DL);
  Glue = Chain.getValue(1);

  SmallVector<CCValAssign, 4> RVLocs;
  CCState RetInfo(CLI.CallConv, CLI.IsVarArg, MF, RVLocs, *DAG.getContext());
  RetInfo.AnalyzeCallResult(Ins, RetCC_Saffron);
  for (const CCValAssign &VA : RVLocs) {
    SDValue Val =
        DAG.getCopyFromReg(Chain, DL, VA.getLocReg(), VA.getLocVT(), Glue);
    Chain = Val.getValue(1);
    Glue = Val.getValue(2);
    InVals.push_back(convertFromLoc(Val, VA, DL, DAG));
  }
  return Chain;
}

bool SaffronTargetLowering::CanLowerReturn(
    CallingConv::ID CallConv, MachineFunction &MF, bool IsVarArg,
    const SmallVectorImpl<ISD::OutputArg> &Outs, LLVMContext &Context,
    const Type *RetTy) const {
  SmallVector<CCValAssign, 4> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, RVLocs, Context);
  return CCInfo.CheckReturn(Outs, RetCC_Saffron);
}

SDValue
SaffronTargetLowering::LowerReturn(SDValue Chain, CallingConv::ID CallConv,
                                   bool IsVarArg,
                                   const SmallVectorImpl<ISD::OutputArg> &Outs,
                                   const SmallVectorImpl<SDValue> &OutVals,
                                   const SDLoc &DL, SelectionDAG &DAG) const {
  MachineFunction &MF = DAG.getMachineFunction();
  SmallVector<CCValAssign, 4> RVLocs;
  CCState CCInfo(CallConv, IsVarArg, MF, RVLocs, *DAG.getContext());
  CCInfo.AnalyzeReturn(Outs, RetCC_Saffron);

  SDValue Glue;
  SmallVector<SDValue, 4> RetOps = {Chain};
  for (unsigned I = 0, E = RVLocs.size(); I != E; ++I) {
    const CCValAssign &VA = RVLocs[I];
    Chain = DAG.getCopyToReg(Chain, DL, VA.getLocReg(),
                             convertToLoc(OutVals[I], VA, DL, DAG), Glue);
    Glue = Chain.getValue(1);
    RetOps.push_back(DAG.getRegister(VA.getLocReg(), VA.getLocVT()));
  }

  // The callee returns the sret pointer in a0 (§3.3).
  if (Register SRet =
          MF.getInfo<SaffronMachineFunctionInfo>()->getSRetReturnReg()) {
    SDValue Val = DAG.getCopyFromReg(Chain, DL, SRet, MVT::i64);
    Chain = DAG.getCopyToReg(Chain, DL, Saffron::R3, Val, Glue);
    Glue = Chain.getValue(1);
    RetOps.push_back(DAG.getRegister(Saffron::R3, MVT::i64));
  }

  RetOps[0] = Chain;
  if (Glue)
    RetOps.push_back(Glue);
  return DAG.getNode(SaffronISD::RET_GLUE, DL, MVT::Other, RetOps);
}

//===----------------------------------------------------------------------===//
// Custom operations
//===----------------------------------------------------------------------===//

SDValue SaffronTargetLowering::LowerOperation(SDValue Op,
                                              SelectionDAG &DAG) const {
  switch (Op.getOpcode()) {
  case ISD::GlobalAddress:
  case ISD::ExternalSymbol:
  case ISD::ConstantPool:
  case ISD::JumpTable:
  case ISD::BlockAddress:
    return lowerAddress(Op, DAG);
  case ISD::SETCC:
    return lowerSETCC(Op, DAG);
  case ISD::SELECT_CC:
    return lowerSELECT_CC(Op, DAG);
  case ISD::BR_CC:
    return lowerBR_CC(Op, DAG);
  case ISD::VASTART:
    return lowerVASTART(Op, DAG);
  case ISD::FRAMEADDR:
    return lowerFRAMEADDR(Op, DAG);
  case ISD::RETURNADDR:
    return lowerRETURNADDR(Op, DAG);
  default:
    llvm_unreachable("unexpected operation to lower");
  }
}

// Frame records (SaffronFrameLowering): fp = sp at entry, the return address
// is saved at fp - 8 and the caller's fp at fp - 16.
SDValue SaffronTargetLowering::lowerFRAMEADDR(SDValue Op,
                                              SelectionDAG &DAG) const {
  MachineFunction &MF = DAG.getMachineFunction();
  MF.getFrameInfo().setFrameAddressIsTaken(true);
  SDLoc DL(Op);
  unsigned Depth = Op.getConstantOperandVal(0);
  SDValue Frame =
      DAG.getCopyFromReg(DAG.getEntryNode(), DL, Saffron::R18, MVT::i64);
  while (Depth--) {
    SDValue Ptr = DAG.getNode(ISD::ADD, DL, MVT::i64, Frame,
                              DAG.getSignedConstant(-16, DL, MVT::i64));
    Frame = DAG.getLoad(MVT::i64, DL, DAG.getEntryNode(), Ptr,
                        MachinePointerInfo());
  }
  return Frame;
}

SDValue SaffronTargetLowering::lowerRETURNADDR(SDValue Op,
                                               SelectionDAG &DAG) const {
  MachineFunction &MF = DAG.getMachineFunction();
  MF.getFrameInfo().setReturnAddressIsTaken(true);
  SDLoc DL(Op);
  unsigned Depth = Op.getConstantOperandVal(0);
  if (Depth) {
    SDValue Frame = lowerFRAMEADDR(
        DAG.getNode(ISD::FRAMEADDR, DL, MVT::i64,
                    DAG.getConstant(Depth, DL, MVT::i64)),
        DAG);
    SDValue Ptr = DAG.getNode(ISD::ADD, DL, MVT::i64, Frame,
                              DAG.getSignedConstant(-8, DL, MVT::i64));
    return DAG.getLoad(MVT::i64, DL, DAG.getEntryNode(), Ptr,
                       MachinePointerInfo());
  }
  Register Reg = MF.addLiveIn(Saffron::R1, &Saffron::GPRRegClass);
  return DAG.getCopyFromReg(DAG.getEntryNode(), DL, Reg, MVT::i64);
}

SDValue SaffronTargetLowering::lowerAddress(SDValue Op,
                                            SelectionDAG &DAG) const {
  SDLoc DL(Op);
  auto Sym = [&](unsigned Flag) -> SDValue {
    switch (Op.getOpcode()) {
    case ISD::GlobalAddress: {
      auto *N = cast<GlobalAddressSDNode>(Op);
      return DAG.getTargetGlobalAddress(N->getGlobal(), DL, MVT::i64,
                                        N->getOffset(), Flag);
    }
    case ISD::ExternalSymbol:
      return DAG.getTargetExternalSymbol(
          cast<ExternalSymbolSDNode>(Op)->getSymbol(), MVT::i64, Flag);
    case ISD::ConstantPool: {
      auto *N = cast<ConstantPoolSDNode>(Op);
      if (N->isMachineConstantPoolEntry())
        return DAG.getTargetConstantPool(N->getMachineCPVal(), MVT::i64,
                                         N->getAlign(), N->getOffset(), Flag);
      return DAG.getTargetConstantPool(N->getConstVal(), MVT::i64,
                                       N->getAlign(), N->getOffset(), Flag);
    }
    case ISD::JumpTable:
      return DAG.getTargetJumpTable(cast<JumpTableSDNode>(Op)->getIndex(),
                                    MVT::i64, Flag);
    case ISD::BlockAddress: {
      auto *N = cast<BlockAddressSDNode>(Op);
      return DAG.getTargetBlockAddress(N->getBlockAddress(), MVT::i64,
                                       N->getOffset(), Flag);
    }
    default:
      llvm_unreachable("not an address");
    }
  };
  SDValue Lo = DAG.getNode(SaffronISD::LO, DL, MVT::i64, Sym(Saffron::MO_LO24));
  return DAG.getNode(SaffronISD::HI, DL, MVT::i64, Lo, Sym(Saffron::MO_HI24));
}

SDValue SaffronTargetLowering::emitCompare(SDValue LHS, SDValue RHS,
                                           ISD::CondCode CC,
                                           unsigned &SaffronCond,
                                           const SDLoc &DL,
                                           SelectionDAG &DAG) const {
  if (LHS.getValueType().isInteger()) {
    if (isa<ConstantSDNode>(LHS) && !isa<ConstantSDNode>(RHS)) {
      std::swap(LHS, RHS);
      CC = ISD::getSetCCSwappedOperands(CC);
    }
    // x > C  ==>  x >= C+1 (and friends), keeping the constant on the right.
    if (auto *C = dyn_cast<ConstantSDNode>(RHS)) {
      int64_t V = C->getSExtValue();
      uint64_t U = C->getZExtValue();
      ISD::CondCode NewCC = ISD::SETCC_INVALID;
      if ((CC == ISD::SETGT || CC == ISD::SETLE) && V != INT64_MAX &&
          isInt<24>(V + 1))
        NewCC = CC == ISD::SETGT ? ISD::SETGE : ISD::SETLT;
      else if ((CC == ISD::SETUGT || CC == ISD::SETULE) && U != UINT64_MAX &&
               isInt<24>(int64_t(U + 1)))
        NewCC = CC == ISD::SETUGT ? ISD::SETUGE : ISD::SETULT;
      if (NewCC != ISD::SETCC_INVALID) {
        CC = NewCC;
        RHS = DAG.getConstant(U + 1, DL, MVT::i64);
      }
    }
    bool Swap = false;
    switch (CC) {
    case ISD::SETEQ:  SaffronCond = SaffronCC::EQ; break;
    case ISD::SETNE:  SaffronCond = SaffronCC::NE; break;
    case ISD::SETLT:  SaffronCond = SaffronCC::LT; break;
    case ISD::SETGE:  SaffronCond = SaffronCC::GE; break;
    case ISD::SETULT: SaffronCond = SaffronCC::LTU; break;
    case ISD::SETUGE: SaffronCond = SaffronCC::GEU; break;
    case ISD::SETGT:  SaffronCond = SaffronCC::LT;  Swap = true; break;
    case ISD::SETLE:  SaffronCond = SaffronCC::GE;  Swap = true; break;
    case ISD::SETUGT: SaffronCond = SaffronCC::LTU; Swap = true; break;
    case ISD::SETULE: SaffronCond = SaffronCC::GEU; Swap = true; break;
    default:
      llvm_unreachable("unexpected integer condition");
    }
    if (Swap)
      std::swap(LHS, RHS);
    return DAG.getNode(SaffronISD::CMP, DL, MVT::Glue, LHS, RHS);
  }

  // FCMP sets ZF if equal and SF if less; unordered sets neither. So EQ,
  // NE, "less" and "not less" are single tests, with or without swapping.
  bool Swap = false;
  switch (CC) {
  case ISD::SETOEQ: case ISD::SETEQ: SaffronCond = SaffronCC::EQ; break;
  case ISD::SETUNE: case ISD::SETNE: SaffronCond = SaffronCC::NE; break;
  case ISD::SETOLT: case ISD::SETLT: SaffronCond = SaffronCC::MI; break;
  case ISD::SETUGE: case ISD::SETGE: SaffronCond = SaffronCC::PL; break;
  case ISD::SETOGT: case ISD::SETGT:
    SaffronCond = SaffronCC::MI;
    Swap = true;
    break;
  case ISD::SETULE: case ISD::SETLE:
    SaffronCond = SaffronCC::PL;
    Swap = true;
    break;
  default:
    return SDValue();
  }
  if (Swap)
    std::swap(LHS, RHS);
  return DAG.getNode(SaffronISD::FCMP, DL, MVT::Glue, LHS, RHS);
}

SDValue SaffronTargetLowering::getSetCCValue(SDValue LHS, SDValue RHS,
                                             ISD::CondCode CC, const SDLoc &DL,
                                             SelectionDAG &DAG) const {
  SDValue One = DAG.getConstant(1, DL, MVT::i64);
  SDValue Zero = DAG.getConstant(0, DL, MVT::i64);
  unsigned SC;
  if (SDValue Glue = emitCompare(LHS, RHS, CC, SC, DL, DAG))
    return DAG.getNode(SaffronISD::SELECT_CC, DL, MVT::i64, One, Zero,
                       DAG.getTargetConstant(SC, DL, MVT::i64), Glue);

  // FP conditions built from two single-test conditions.
  auto V = [&](ISD::CondCode C, SDValue A, SDValue B) {
    return getSetCCValue(A, B, C, DL, DAG);
  };
  auto Or = [&](SDValue A, SDValue B) {
    return DAG.getNode(ISD::OR, DL, MVT::i64, A, B);
  };
  auto Not = [&](SDValue A) {
    return DAG.getNode(ISD::XOR, DL, MVT::i64, A, One);
  };
  switch (CC) {
  case ISD::SETOLE:
    return Or(V(ISD::SETOLT, LHS, RHS), V(ISD::SETOEQ, LHS, RHS));
  case ISD::SETOGE:
    return Or(V(ISD::SETOGT, LHS, RHS), V(ISD::SETOEQ, LHS, RHS));
  case ISD::SETONE:
    return Or(V(ISD::SETOLT, LHS, RHS), V(ISD::SETOGT, LHS, RHS));
  case ISD::SETUEQ:
    return Not(V(ISD::SETONE, LHS, RHS));
  case ISD::SETULT:
    return Not(V(ISD::SETOGE, LHS, RHS));
  case ISD::SETUGT:
    return Not(V(ISD::SETOLE, LHS, RHS));
  case ISD::SETO:
    return DAG.getNode(ISD::AND, DL, MVT::i64, V(ISD::SETOEQ, LHS, LHS),
                       V(ISD::SETOEQ, RHS, RHS));
  case ISD::SETUO:
    return Or(V(ISD::SETUNE, LHS, LHS), V(ISD::SETUNE, RHS, RHS));
  case ISD::SETTRUE:
  case ISD::SETTRUE2:
    return One;
  case ISD::SETFALSE:
  case ISD::SETFALSE2:
    return Zero;
  default:
    llvm_unreachable("unexpected FP condition");
  }
}

SDValue SaffronTargetLowering::lowerSETCC(SDValue Op, SelectionDAG &DAG) const {
  return getSetCCValue(Op.getOperand(0), Op.getOperand(1),
                       cast<CondCodeSDNode>(Op.getOperand(2))->get(), SDLoc(Op),
                       DAG);
}

SDValue SaffronTargetLowering::lowerSELECT_CC(SDValue Op,
                                              SelectionDAG &DAG) const {
  SDLoc DL(Op);
  SDValue LHS = Op.getOperand(0), RHS = Op.getOperand(1);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(4))->get();
  unsigned SC;
  SDValue Glue = emitCompare(LHS, RHS, CC, SC, DL, DAG);
  if (!Glue)
    Glue = emitCompare(getSetCCValue(LHS, RHS, CC, DL, DAG),
                       DAG.getConstant(0, DL, MVT::i64), ISD::SETNE, SC, DL,
                       DAG);
  return DAG.getNode(SaffronISD::SELECT_CC, DL, Op.getValueType(),
                     Op.getOperand(2), Op.getOperand(3),
                     DAG.getTargetConstant(SC, DL, MVT::i64), Glue);
}

SDValue SaffronTargetLowering::lowerBR_CC(SDValue Op, SelectionDAG &DAG) const {
  SDLoc DL(Op);
  SDValue Chain = Op.getOperand(0);
  ISD::CondCode CC = cast<CondCodeSDNode>(Op.getOperand(1))->get();
  SDValue LHS = Op.getOperand(2), RHS = Op.getOperand(3);
  SDValue Dest = Op.getOperand(4);
  unsigned SC;
  SDValue Glue = emitCompare(LHS, RHS, CC, SC, DL, DAG);
  if (!Glue)
    Glue = emitCompare(getSetCCValue(LHS, RHS, CC, DL, DAG),
                       DAG.getConstant(0, DL, MVT::i64), ISD::SETNE, SC, DL,
                       DAG);
  return DAG.getNode(SaffronISD::BR_CC, DL, MVT::Other, Chain, Dest,
                     DAG.getTargetConstant(SC, DL, MVT::i64), Glue);
}

// va_list is a char * to the next stack slot; all variadic arguments are on
// the stack, so va_start just stores the address of the first one.
SDValue SaffronTargetLowering::lowerVASTART(SDValue Op,
                                            SelectionDAG &DAG) const {
  MachineFunction &MF = DAG.getMachineFunction();
  auto *FuncInfo = MF.getInfo<SaffronMachineFunctionInfo>();
  SDLoc DL(Op);
  SDValue FI = DAG.getFrameIndex(FuncInfo->getVarArgsFrameIndex(), MVT::i64);
  const Value *SV = cast<SrcValueSDNode>(Op.getOperand(2))->getValue();
  return DAG.getStore(Op.getOperand(0), DL, FI, Op.getOperand(1),
                      MachinePointerInfo(SV));
}

//===----------------------------------------------------------------------===//
// SELECT pseudo expansion
//===----------------------------------------------------------------------===//

MachineBasicBlock *
SaffronTargetLowering::EmitInstrWithCustomInserter(MachineInstr &MI,
                                                   MachineBasicBlock *BB) const {
  assert((MI.getOpcode() == Saffron::SELECT_GPR ||
          MI.getOpcode() == Saffron::SELECT_FPR) &&
         "unexpected instruction to insert");
  const TargetInstrInfo &TII = *Subtarget.getInstrInfo();
  DebugLoc DL = MI.getDebugLoc();

  //  ThisMBB:  ...; Bcc SinkMBB          (FLAGS set by the glued compare)
  //  FalseMBB: (fall through)
  //  SinkMBB:  dst = phi [t, ThisMBB], [f, FalseMBB]
  const BasicBlock *LLVMBB = BB->getBasicBlock();
  MachineFunction *MF = BB->getParent();
  MachineFunction::iterator It = ++BB->getIterator();
  MachineBasicBlock *ThisMBB = BB;
  MachineBasicBlock *FalseMBB = MF->CreateMachineBasicBlock(LLVMBB);
  MachineBasicBlock *SinkMBB = MF->CreateMachineBasicBlock(LLVMBB);
  MF->insert(It, FalseMBB);
  MF->insert(It, SinkMBB);

  SinkMBB->splice(SinkMBB->begin(), BB,
                  std::next(MachineBasicBlock::iterator(MI)), BB->end());
  SinkMBB->transferSuccessorsAndUpdatePHIs(BB);
  BB->addSuccessor(FalseMBB);
  BB->addSuccessor(SinkMBB);

  auto CC = SaffronCC::CondCode(MI.getOperand(3).getImm());
  BuildMI(BB, DL, TII.get(SaffronInstrInfo::getBranchOpcode(CC)))
      .addMBB(SinkMBB);

  FalseMBB->addSuccessor(SinkMBB);

  BuildMI(*SinkMBB, SinkMBB->begin(), DL, TII.get(Saffron::PHI),
          MI.getOperand(0).getReg())
      .addReg(MI.getOperand(1).getReg())
      .addMBB(ThisMBB)
      .addReg(MI.getOperand(2).getReg())
      .addMBB(FalseMBB);

  MI.eraseFromParent();
  return SinkMBB;
}

//===----------------------------------------------------------------------===//
// Target hooks
//===----------------------------------------------------------------------===//

bool SaffronTargetLowering::isLegalICmpImmediate(int64_t Imm) const {
  return isInt<24>(Imm);
}

bool SaffronTargetLowering::isLegalAddImmediate(int64_t Imm) const {
  return isInt<24>(Imm);
}

// Memory operands are [reg + simm24].
bool SaffronTargetLowering::isLegalAddressingMode(const DataLayout &DL,
                                                  const AddrMode &AM, Type *Ty,
                                                  unsigned AS,
                                                  Instruction *I) const {
  if (AM.BaseGV || !isInt<24>(AM.BaseOffs))
    return false;
  switch (AM.Scale) {
  case 0:
    return true;
  case 1:
    return !AM.HasBaseReg;
  default:
    return false;
  }
}

std::pair<unsigned, const TargetRegisterClass *>
SaffronTargetLowering::getRegForInlineAsmConstraint(
    const TargetRegisterInfo *TRI, StringRef Constraint, MVT VT) const {
  if (Constraint.size() == 1) {
    switch (Constraint[0]) {
    case 'r':
      return {0U, &Saffron::GPRRegClass};
    case 'f':
      return {0U, &Saffron::FPRRegClass};
    default:
      break;
    }
  }
  return TargetLowering::getRegForInlineAsmConstraint(TRI, Constraint, VT);
}
