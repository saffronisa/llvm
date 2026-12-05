//===-- SaffronISelDAGToDAG.cpp - Saffron instruction selection -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "Saffron.h"
#include "SaffronTargetMachine.h"
#include "llvm/CodeGen/SelectionDAGISel.h"
#include "llvm/Support/MathExtras.h"

using namespace llvm;

#define DEBUG_TYPE "saffron-isel"
#define PASS_NAME "Saffron DAG->DAG Pattern Instruction Selection"

namespace {

class SaffronDAGToDAGISel : public SelectionDAGISel {
public:
  SaffronDAGToDAGISel() = delete;
  SaffronDAGToDAGISel(SaffronTargetMachine &TM, CodeGenOptLevel OL)
      : SelectionDAGISel(TM, OL) {}

  void Select(SDNode *N) override;

  bool SelectAddrRI(SDValue Addr, SDValue &Base, SDValue &Offset);

  bool SelectInlineAsmMemoryOperand(const SDValue &Op,
                                    InlineAsm::ConstraintCode ConstraintID,
                                    std::vector<SDValue> &OutOps) override;

private:
  SDNode *selectConstant(const SDLoc &DL, int64_t Imm);

#include "SaffronGenDAGISel.inc"
};

class SaffronDAGToDAGISelLegacy : public SelectionDAGISelLegacy {
public:
  static char ID;
  SaffronDAGToDAGISelLegacy(SaffronTargetMachine &TM, CodeGenOptLevel OL)
      : SelectionDAGISelLegacy(
            ID, std::make_unique<SaffronDAGToDAGISel>(TM, OL)) {}
};

} // namespace

char SaffronDAGToDAGISelLegacy::ID;

INITIALIZE_PASS(SaffronDAGToDAGISelLegacy, DEBUG_TYPE, PASS_NAME, false, false)

FunctionPass *llvm::createSaffronISelDag(SaffronTargetMachine &TM,
                                         CodeGenOptLevel OL) {
  return new SaffronDAGToDAGISelLegacy(TM, OL);
}

// 64-bit constants (docs/abi.md §5):
//   simm24 / uimm24      LDI / LDIU                    (patterns)
//   48-bit signed        LDIU lo24; LDIH hi24
//   anything else        hi32 << 32 | zext(lo32)
SDNode *SaffronDAGToDAGISel::selectConstant(const SDLoc &DL, int64_t Imm) {
  auto Ldi = [&](int64_t V) -> SDNode * {
    if (isInt<24>(V))
      return CurDAG->getMachineNode(Saffron::LDI, DL, MVT::i64,
                                    CurDAG->getTargetConstant(V, DL, MVT::i64));
    assert(isUInt<24>(V));
    return CurDAG->getMachineNode(Saffron::LDIU, DL, MVT::i64,
                                  CurDAG->getTargetConstant(V, DL, MVT::i64));
  };
  // Builds a value that fits in 48 bits, either sign- or zero-extended.
  auto Build48 = [&](uint64_t V, bool Signed) -> SDNode * {
    if (Signed ? isInt<24>(int64_t(V)) : isUInt<24>(V))
      return Ldi(int64_t(V));
    SDNode *Lo = Ldi(int64_t(V & 0xFFFFFF));
    uint64_t Hi = (V >> 24) & 0xFFFFFF;
    // LDIH takes a signed imm24 operand, LDIUH an unsigned one.
    int64_t HiOp = Signed ? SignExtend64<24>(Hi) : int64_t(Hi);
    return CurDAG->getMachineNode(
        Signed ? Saffron::LDIH : Saffron::LDIUH, DL, MVT::i64, SDValue(Lo, 0),
        CurDAG->getTargetConstant(HiOp, DL, MVT::i64));
  };

  if (isInt<24>(Imm) || isUInt<24>(Imm))
    return Ldi(Imm);
  if (isInt<48>(Imm))
    return Build48(uint64_t(Imm), /*Signed=*/true);

  int64_t Hi = Imm >> 32;
  uint64_t Lo = uint64_t(Imm) & 0xFFFFFFFF;
  SDNode *HiN = Build48(uint64_t(Hi), /*Signed=*/true);
  SDNode *Shifted = CurDAG->getMachineNode(
      Saffron::SHLI, DL, MVT::i64, SDValue(HiN, 0),
      CurDAG->getTargetConstant(32, DL, MVT::i64));
  if (Lo == 0)
    return Shifted;
  SDNode *LoN = Build48(Lo, /*Signed=*/false);
  return CurDAG->getMachineNode(Saffron::OR, DL, MVT::i64, SDValue(Shifted, 0),
                                SDValue(LoN, 0));
}

void SaffronDAGToDAGISel::Select(SDNode *N) {
  if (N->isMachineOpcode()) {
    N->setNodeId(-1);
    return;
  }
  SDLoc DL(N);

  switch (N->getOpcode()) {
  case ISD::Constant: {
    int64_t Imm = cast<ConstantSDNode>(N)->getSExtValue();
    if (isInt<24>(Imm) || isUInt<24>(Imm))
      break; // patterns
    ReplaceNode(N, selectConstant(DL, Imm));
    return;
  }
  case ISD::ConstantFP: {
    // Build the bit pattern in a GPR and move it over (no FP immediates).
    int64_t Bits = cast<ConstantFPSDNode>(N)
                       ->getValueAPF()
                       .bitcastToAPInt()
                       .getSExtValue();
    SDNode *Int = selectConstant(DL, Bits);
    CurDAG->SelectNodeTo(N, Saffron::FMOVI_I2F, MVT::f64, SDValue(Int, 0));
    return;
  }
  case ISD::FrameIndex: {
    int FI = cast<FrameIndexSDNode>(N)->getIndex();
    SDValue TFI = CurDAG->getTargetFrameIndex(FI, MVT::i64);
    CurDAG->SelectNodeTo(N, Saffron::ADDI, MVT::i64, TFI,
                         CurDAG->getTargetConstant(0, DL, MVT::i64));
    return;
  }
  default:
    break;
  }

  SelectCode(N);
}

bool SaffronDAGToDAGISel::SelectAddrRI(SDValue Addr, SDValue &Base,
                                       SDValue &Offset) {
  SDLoc DL(Addr);
  auto AsBase = [&](SDValue V) {
    if (auto *FIN = dyn_cast<FrameIndexSDNode>(V))
      return CurDAG->getTargetFrameIndex(FIN->getIndex(), MVT::i64);
    return V;
  };

  if (CurDAG->isBaseWithConstantOffset(Addr)) {
    int64_t Off = cast<ConstantSDNode>(Addr.getOperand(1))->getSExtValue();
    if (isInt<24>(Off)) {
      Base = AsBase(Addr.getOperand(0));
      Offset = CurDAG->getTargetConstant(Off, DL, MVT::i64);
      return true;
    }
  }
  Base = AsBase(Addr);
  Offset = CurDAG->getTargetConstant(0, DL, MVT::i64);
  return true;
}

bool SaffronDAGToDAGISel::SelectInlineAsmMemoryOperand(
    const SDValue &Op, InlineAsm::ConstraintCode ConstraintID,
    std::vector<SDValue> &OutOps) {
  switch (ConstraintID) {
  case InlineAsm::ConstraintCode::m: {
    SDValue Base, Offset;
    SelectAddrRI(Op, Base, Offset);
    OutOps.push_back(Base);
    OutOps.push_back(Offset);
    return false;
  }
  default:
    return true;
  }
}
