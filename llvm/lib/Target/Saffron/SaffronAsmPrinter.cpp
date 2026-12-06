//===-- SaffronAsmPrinter.cpp - Saffron assembly printer ------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Lowers MachineInstrs to MCInsts. Each MCInst becomes one bundle in the
// code emitter. A MachineInstr BUNDLE formed by the packetizer
// (SaffronPacketizer.cpp) becomes a BUNDLE MCInst: PRED 0, then the
// operations in execution order.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronBaseInfo.h"
#include "MCTargetDesc/SaffronInstPrinter.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "Saffron.h"
#include "SaffronTargetMachine.h"
#include "TargetInfo/SaffronTargetInfo.h"
#include "llvm/CodeGen/AsmPrinter.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/ErrorHandling.h"

using namespace llvm;

#define DEBUG_TYPE "asm-printer"

static MCOperand lowerSymbolOperand(const MachineOperand &MO, MCSymbol *Sym,
                                    AsmPrinter &AP) {
  MCContext &Ctx = AP.OutContext;
  const MCExpr *Expr = MCSymbolRefExpr::create(Sym, Ctx);
  if (!MO.isJTI() && !MO.isMBB() && MO.getOffset() != 0)
    Expr = MCBinaryExpr::createAdd(
        Expr, MCConstantExpr::create(MO.getOffset(), Ctx), Ctx);
  switch (MO.getTargetFlags()) {
  case Saffron::MO_None:
    break;
  case Saffron::MO_LO24:
    Expr = MCSpecifierExpr::create(Expr, Saffron::S_LO24, Ctx);
    break;
  case Saffron::MO_HI24:
    Expr = MCSpecifierExpr::create(Expr, Saffron::S_HI24, Ctx);
    break;
  default:
    llvm_unreachable("unknown Saffron operand flag");
  }
  return MCOperand::createExpr(Expr);
}

void llvm::lowerSaffronMachineInstrToMCInst(const MachineInstr *MI,
                                            MCInst &OutMI, AsmPrinter &AP) {
  OutMI.setOpcode(MI->getOpcode());
  for (const MachineOperand &MO : MI->operands()) {
    MCOperand MCOp;
    switch (MO.getType()) {
    case MachineOperand::MO_Register:
      if (MO.isImplicit())
        continue;
      MCOp = MCOperand::createReg(MO.getReg());
      break;
    case MachineOperand::MO_Immediate:
      MCOp = MCOperand::createImm(MO.getImm());
      break;
    case MachineOperand::MO_MachineBasicBlock:
      MCOp = lowerSymbolOperand(MO, MO.getMBB()->getSymbol(), AP);
      break;
    case MachineOperand::MO_GlobalAddress:
      MCOp = lowerSymbolOperand(MO, AP.getSymbol(MO.getGlobal()), AP);
      break;
    case MachineOperand::MO_ExternalSymbol:
      MCOp = lowerSymbolOperand(
          MO, AP.GetExternalSymbolSymbol(MO.getSymbolName()), AP);
      break;
    case MachineOperand::MO_JumpTableIndex:
      MCOp = lowerSymbolOperand(MO, AP.GetJTISymbol(MO.getIndex()), AP);
      break;
    case MachineOperand::MO_ConstantPoolIndex:
      MCOp = lowerSymbolOperand(MO, AP.GetCPISymbol(MO.getIndex()), AP);
      break;
    case MachineOperand::MO_BlockAddress:
      MCOp = lowerSymbolOperand(
          MO, AP.GetBlockAddressSymbol(MO.getBlockAddress()), AP);
      break;
    case MachineOperand::MO_RegisterMask:
      continue;
    default:
      llvm_unreachable("unknown operand type");
    }
    OutMI.addOperand(MCOp);
  }
}

namespace {
class SaffronAsmPrinter : public AsmPrinter {
public:
  static char ID;

  SaffronAsmPrinter(TargetMachine &TM, std::unique_ptr<MCStreamer> Streamer)
      : AsmPrinter(TM, std::move(Streamer), ID) {}

  StringRef getPassName() const override { return "Saffron Assembly Printer"; }

  void emitInstruction(const MachineInstr *MI) override {
    if (!MI->isBundle()) {
      MCInst I;
      lowerSaffronMachineInstrToMCInst(MI, I, *this);
      EmitToStreamer(*OutStreamer, I);
      return;
    }

    MCInst B;
    B.setOpcode(Saffron::BUNDLE);
    B.addOperand(MCOperand::createImm(0)); // PRED: unconditional
    for (auto I = std::next(MI->getIterator()),
              E = MI->getParent()->instr_end();
         I != E && I->isInsideBundle(); ++I) {
      if (I->isMetaInstruction())
        continue;
      MCInst *Op = OutContext.createMCInst();
      lowerSaffronMachineInstrToMCInst(&*I, *Op, *this);
      // MCStreamer::emitInstruction only scans the top-level operands for
      // symbols; register the ones the operations use.
      for (const MCOperand &MO : *Op)
        if (MO.isExpr())
          OutStreamer->visitUsedExpr(*MO.getExpr());
      B.addOperand(MCOperand::createInst(Op));
    }
    EmitToStreamer(*OutStreamer, B);
  }

  bool PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                       const char *ExtraCode, raw_ostream &OS) override {
    if (!AsmPrinter::PrintAsmOperand(MI, OpNo, ExtraCode, OS))
      return false;
    const MachineOperand &MO = MI->getOperand(OpNo);
    if (ExtraCode && ExtraCode[0])
      return true;
    switch (MO.getType()) {
    case MachineOperand::MO_Register:
      OS << SaffronInstPrinter::getRegisterName(MO.getReg());
      return false;
    case MachineOperand::MO_Immediate:
      OS << '#' << MO.getImm();
      return false;
    default:
      return true;
    }
  }

  bool PrintAsmMemoryOperand(const MachineInstr *MI, unsigned OpNo,
                             const char *ExtraCode, raw_ostream &OS) override {
    if (ExtraCode && ExtraCode[0])
      return true;
    const MachineOperand &Base = MI->getOperand(OpNo);
    const MachineOperand &Off = MI->getOperand(OpNo + 1);
    if (!Base.isReg() || !Off.isImm())
      return true;
    OS << '[' << SaffronInstPrinter::getRegisterName(Base.getReg()) << " + "
       << Off.getImm() << ']';
    return false;
  }
};
} // namespace

char SaffronAsmPrinter::ID = 0;

INITIALIZE_PASS(SaffronAsmPrinter, "saffron-asm-printer",
                "Saffron Assembly Printer", false, false)

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronAsmPrinter() {
  RegisterAsmPrinter<SaffronAsmPrinter> X(getTheSaffronTarget());
}
