//===-- SaffronAsmParser.cpp - Parse Saffron assembly ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Accepts the operand syntax of the vasm Saffron backend:
//   registers   r0-r31, f0-f31, ABI names (zero ra sp a0-a7 t0-t6 s0-s11
//               tp at) and fp (= s0); case-insensitive
//   immediates  #expr or a bare expr; %lo24(expr) and %hi24(expr) select
//               bits [23:0] and [47:24]
//   memory      [rs1] or [rs1 + expr]
//   targets     a label or an expression using '.' (the bundle start)
// Mnemonics are case-insensitive; a size suffix .8/.16/.32/.64 selects the
// operand width (no suffix = .64).
//
// Bundles: "op1 || op2 || op3 || ctrl" packs operations into one bundle in
// execution order: up to three ALU operations (slots 1, 2, 3), then at most
// one control operation (slot 0), which must be last. "||" is therefore not
// a logical-or operator in operand expressions (it still is inside
// parentheses and in directives). "pred rN" (r1-r15; r0 = none) sets the
// header predicate of the next bundle. The disassembler prints both forms.
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/SaffronBaseInfo.h"
#include "MCTargetDesc/SaffronMCTargetDesc.h"
#include "TargetInfo/SaffronTargetInfo.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCParser/AsmLexer.h"
#include "llvm/MC/MCParser/MCParsedAsmOperand.h"
#include "llvm/MC/MCParser/MCTargetAsmParser.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/MathExtras.h"

using namespace llvm;

static MCRegister MatchRegisterName(StringRef Name);
static MCRegister MatchRegisterAltName(StringRef Name);

namespace {

struct SaffronOperand;

class SaffronAsmParser : public MCTargetAsmParser {

#define GET_ASSEMBLER_HEADER
#include "SaffronGenAsmMatcher.inc"

  bool parseInstruction(ParseInstructionInfo &Info, StringRef Name,
                        SMLoc NameLoc, OperandVector &Operands) override;
  bool parseRegister(MCRegister &Reg, SMLoc &StartLoc, SMLoc &EndLoc) override;
  ParseStatus tryParseRegister(MCRegister &Reg, SMLoc &StartLoc,
                               SMLoc &EndLoc) override;
  bool matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                               OperandVector &Operands, MCStreamer &Out,
                               uint64_t &ErrorInfo,
                               bool MatchingInlineAsm) override;

  MCRegister matchRegister(StringRef Name) const;
  bool parseOperand(OperandVector &Operands);
  bool parseOperands(OperandVector &Operands);
  bool parseExpr(const MCExpr *&Res, SMLoc &EndLoc);
  bool parseBinOpRHS(unsigned Precedence, const MCExpr *&Res, SMLoc &EndLoc);
  bool matchOperation(OperandVector &Operands, MCInst &Inst, SMLoc IDLoc,
                      uint64_t &ErrorInfo, bool MatchingInlineAsm);

  // The operations after the first one of an "op || op ..." line.
  SmallVector<SmallVector<std::unique_ptr<MCParsedAsmOperand>, 8>, 3> BundleRest;
  // Header predicate register for the next bundle, set by "pred rN".
  unsigned PendingPred = 0;
  bool parseImmediate(OperandVector &Operands);
  bool parseMemory(OperandVector &Operands);

public:
  enum SaffronMatchResultTy {
    Match_Dummy = FIRST_TARGET_MATCH_RESULT_TY,
#define GET_OPERAND_DIAGNOSTIC_TYPES
#include "SaffronGenAsmMatcher.inc"
#undef GET_OPERAND_DIAGNOSTIC_TYPES
  };

  SaffronAsmParser(const MCSubtargetInfo &STI, MCAsmParser &,
                   const MCInstrInfo &MII)
      : MCTargetAsmParser(STI, MII) {
    setAvailableFeatures(ComputeAvailableFeatures(STI.getFeatureBits()));
  }
};

struct SaffronOperand : public MCParsedAsmOperand {
  enum KindTy { Token, Register, Immediate } Kind;
  SMLoc StartLoc, EndLoc;
  std::string TokStorage; // owns the (lower-cased) token text
  StringRef Tok;
  MCRegister Reg;
  const MCExpr *Imm = nullptr;

  SaffronOperand(KindTy K, SMLoc S, SMLoc E) : Kind(K), StartLoc(S), EndLoc(E) {}

  static std::unique_ptr<SaffronOperand> createToken(StringRef Str, SMLoc S) {
    auto Op = std::make_unique<SaffronOperand>(Token, S, S);
    Op->TokStorage = Str.str();
    Op->Tok = Op->TokStorage;
    return Op;
  }
  static std::unique_ptr<SaffronOperand> createReg(MCRegister R, SMLoc S,
                                                   SMLoc E) {
    auto Op = std::make_unique<SaffronOperand>(Register, S, E);
    Op->Reg = R;
    return Op;
  }
  static std::unique_ptr<SaffronOperand> createImm(const MCExpr *Val, SMLoc S,
                                                   SMLoc E) {
    auto Op = std::make_unique<SaffronOperand>(Immediate, S, E);
    Op->Imm = Val;
    return Op;
  }

  bool isToken() const override { return Kind == Token; }
  bool isReg() const override { return Kind == Register; }
  bool isImm() const override { return Kind == Immediate; }
  bool isMem() const override { return false; }
  SMLoc getStartLoc() const override { return StartLoc; }
  SMLoc getEndLoc() const override { return EndLoc; }
  StringRef getToken() const {
    assert(isToken());
    return Tok;
  }
  MCRegister getReg() const override {
    assert(isReg());
    return Reg;
  }

  bool getConstant(int64_t &V) const {
    if (!isImm())
      return false;
    if (const auto *CE = dyn_cast<MCConstantExpr>(Imm)) {
      V = CE->getValue();
      return true;
    }
    return false;
  }

  // imm24 fields: a constant in range, or any symbolic expression (it gets
  // a relocation or a fixup).
  bool isSImm24() const {
    if (!isImm())
      return false;
    int64_t V;
    return !getConstant(V) || isInt<24>(V);
  }
  bool isUImm24() const {
    if (!isImm())
      return false;
    int64_t V;
    // Like vasm, accept negative values that fit 24 bits and keep the low
    // 24 bits.
    return !getConstant(V) ||
           (V >= -(int64_t(1) << 23) && V < (int64_t(1) << 24));
  }
  // Control-slot immediates have no relocation: constants only.
  bool isUImm8() const {
    int64_t V;
    return getConstant(V) && isUInt<8>(V);
  }
  bool isCtrlImm24() const {
    int64_t V;
    return getConstant(V) && isUInt<24>(V);
  }
  // A plain number would be ambiguous (vasm reads it as an absolute
  // address), so a target must be symbolic.
  bool isBrTarget() const {
    int64_t V;
    return isImm() && !getConstant(V);
  }

  void addRegOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    Inst.addOperand(MCOperand::createReg(getReg()));
  }
  void addImmOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    int64_t V;
    if (getConstant(V))
      Inst.addOperand(MCOperand::createImm(V));
    else
      Inst.addOperand(MCOperand::createExpr(Imm));
  }

  void print(raw_ostream &OS, const MCAsmInfo &MAI) const override {
    switch (Kind) {
    case Token:
      OS << "Token: " << Tok;
      break;
    case Register:
      OS << "Reg: " << Reg.id();
      break;
    case Immediate:
      OS << "Imm: ";
      MAI.printExpr(OS, *Imm);
      break;
    }
  }
};

} // end anonymous namespace

#define GET_REGISTER_MATCHER
#define GET_MATCHER_IMPLEMENTATION
#define GET_MNEMONIC_SPELL_CHECKER
#include "SaffronGenAsmMatcher.inc"

MCRegister SaffronAsmParser::matchRegister(StringRef Name) const {
  std::string Lower = Name.lower();
  if (Lower == "flags")
    return MCRegister();
  if (Lower == "fp")
    return Saffron::R18;
  MCRegister R = MatchRegisterName(Lower);
  if (!R)
    R = MatchRegisterAltName(Lower);
  return R;
}

ParseStatus SaffronAsmParser::tryParseRegister(MCRegister &Reg,
                                               SMLoc &StartLoc, SMLoc &EndLoc) {
  const AsmToken &Tok = getTok();
  if (Tok.isNot(AsmToken::Identifier))
    return ParseStatus::NoMatch;
  Reg = matchRegister(Tok.getIdentifier());
  if (!Reg)
    return ParseStatus::NoMatch;
  StartLoc = Tok.getLoc();
  EndLoc = Tok.getEndLoc();
  Lex();
  return ParseStatus::Success;
}

bool SaffronAsmParser::parseRegister(MCRegister &Reg, SMLoc &StartLoc,
                                     SMLoc &EndLoc) {
  if (!tryParseRegister(Reg, StartLoc, EndLoc).isSuccess())
    return Error(getTok().getLoc(), "invalid register name");
  return false;
}

// Immediate: optional '#', then an expression or %lo24(expr) / %hi24(expr).
bool SaffronAsmParser::parseImmediate(OperandVector &Operands) {
  SMLoc S = getTok().getLoc();
  if (getTok().is(AsmToken::Hash))
    Lex();

  const MCExpr *E;
  SMLoc End;
  if (getTok().is(AsmToken::Percent)) {
    Lex();
    if (getTok().isNot(AsmToken::Identifier))
      return Error(getTok().getLoc(), "expected %lo24 or %hi24");
    Saffron::Specifier Spec =
        StringSwitch<Saffron::Specifier>(getTok().getIdentifier().lower())
            .Case("lo24", Saffron::S_LO24)
            .Case("hi24", Saffron::S_HI24)
            .Default(Saffron::S_None);
    if (Spec == Saffron::S_None)
      return Error(getTok().getLoc(), "unknown specifier, expected %lo24 or "
                                      "%hi24");
    Lex();
    if (parseToken(AsmToken::LParen, "expected '('"))
      return true;
    const MCExpr *Sub;
    if (getParser().parseExpression(Sub))
      return true;
    End = getTok().getEndLoc();
    if (parseToken(AsmToken::RParen, "expected ')'"))
      return true;
    int64_t V;
    if (Sub->evaluateAsAbsolute(V)) {
      uint64_t U = static_cast<uint64_t>(V);
      E = MCConstantExpr::create(
          Spec == Saffron::S_LO24 ? (U & 0xFFFFFF) : ((U >> 24) & 0xFFFFFF),
          getContext());
    } else {
      E = MCSpecifierExpr::create(Sub, Spec, getContext(), S);
    }
  } else {
    if (parseExpr(E, End))
      return true;
    int64_t V;
    if (E->evaluateAsAbsolute(V))
      E = MCConstantExpr::create(V, getContext());
  }
  Operands.push_back(SaffronOperand::createImm(E, S, End));
  return false;
}

// [rs1] or [rs1 + expr]. "[rs1 - n]" is read as "[rs1 + -n]".
bool SaffronAsmParser::parseMemory(OperandVector &Operands) {
  Operands.push_back(SaffronOperand::createToken("[", getTok().getLoc()));
  Lex(); // '['

  MCRegister Reg;
  SMLoc RS, RE;
  if (!tryParseRegister(Reg, RS, RE).isSuccess())
    return Error(getTok().getLoc(), "expected base register");
  Operands.push_back(SaffronOperand::createReg(Reg, RS, RE));

  if (getTok().is(AsmToken::Plus) || getTok().is(AsmToken::Minus)) {
    Operands.push_back(SaffronOperand::createToken("+", getTok().getLoc()));
    if (getTok().is(AsmToken::Plus))
      Lex();
    // A leading '-' stays in the stream and is parsed as a negation.
    if (parseImmediate(Operands))
      return true;
  }

  if (getTok().isNot(AsmToken::RBrac))
    return Error(getTok().getLoc(), "expected ']'");
  Operands.push_back(SaffronOperand::createToken("]", getTok().getLoc()));
  Lex();
  return false;
}

bool SaffronAsmParser::parseOperand(OperandVector &Operands) {
  if (getTok().is(AsmToken::LBrac))
    return parseMemory(Operands);

  MCRegister Reg;
  SMLoc S, E;
  if (tryParseRegister(Reg, S, E).isSuccess()) {
    Operands.push_back(SaffronOperand::createReg(Reg, S, E));
    return false;
  }
  return parseImmediate(Operands);
}

// The GNU binary operators and precedences, without '||' (precedence 1),
// which separates the operations of a bundle.
static unsigned getBinOpPrecedence(AsmToken::TokenKind K,
                                   MCBinaryExpr::Opcode &Kind,
                                   bool LogicalShr) {
  switch (K) {
  default:
    return 0;
  case AsmToken::AmpAmp:
    Kind = MCBinaryExpr::LAnd;
    return 2;
  case AsmToken::EqualEqual:
    Kind = MCBinaryExpr::EQ;
    return 3;
  case AsmToken::ExclaimEqual:
  case AsmToken::LessGreater:
    Kind = MCBinaryExpr::NE;
    return 3;
  case AsmToken::Less:
    Kind = MCBinaryExpr::LT;
    return 3;
  case AsmToken::LessEqual:
    Kind = MCBinaryExpr::LTE;
    return 3;
  case AsmToken::Greater:
    Kind = MCBinaryExpr::GT;
    return 3;
  case AsmToken::GreaterEqual:
    Kind = MCBinaryExpr::GTE;
    return 3;
  case AsmToken::Plus:
    Kind = MCBinaryExpr::Add;
    return 4;
  case AsmToken::Minus:
    Kind = MCBinaryExpr::Sub;
    return 4;
  case AsmToken::Pipe:
    Kind = MCBinaryExpr::Or;
    return 5;
  case AsmToken::Exclaim:
    Kind = MCBinaryExpr::OrNot;
    return 5;
  case AsmToken::Caret:
    Kind = MCBinaryExpr::Xor;
    return 5;
  case AsmToken::Amp:
    Kind = MCBinaryExpr::And;
    return 5;
  case AsmToken::Star:
    Kind = MCBinaryExpr::Mul;
    return 6;
  case AsmToken::Slash:
    Kind = MCBinaryExpr::Div;
    return 6;
  case AsmToken::Percent:
    Kind = MCBinaryExpr::Mod;
    return 6;
  case AsmToken::LessLess:
    Kind = MCBinaryExpr::Shl;
    return 6;
  case AsmToken::GreaterGreater:
    Kind = LogicalShr ? MCBinaryExpr::LShr : MCBinaryExpr::AShr;
    return 6;
  }
}

bool SaffronAsmParser::parseBinOpRHS(unsigned Precedence, const MCExpr *&Res,
                                     SMLoc &EndLoc) {
  bool LogicalShr = getContext().getAsmInfo().shouldUseLogicalShr();
  SMLoc StartLoc = getTok().getLoc();
  while (true) {
    MCBinaryExpr::Opcode Kind = MCBinaryExpr::Add;
    unsigned TokPrec = getBinOpPrecedence(getTok().getKind(), Kind, LogicalShr);
    if (TokPrec < Precedence)
      return false;
    Lex();
    const MCExpr *RHS;
    if (getParser().parsePrimaryExpr(RHS, EndLoc, nullptr))
      return true;
    MCBinaryExpr::Opcode Dummy;
    unsigned NextTokPrec =
        getBinOpPrecedence(getTok().getKind(), Dummy, LogicalShr);
    if (TokPrec < NextTokPrec && parseBinOpRHS(TokPrec + 1, RHS, EndLoc))
      return true;
    Res = MCBinaryExpr::create(Kind, Res, RHS, getContext(), StartLoc);
  }
}

// An operand expression: like MCAsmParser::parseExpression, but it stops at
// '||'.
bool SaffronAsmParser::parseExpr(const MCExpr *&Res, SMLoc &EndLoc) {
  if (getParser().parsePrimaryExpr(Res, EndLoc, nullptr))
    return true;
  return parseBinOpRHS(2, Res, EndLoc);
}

// The operands of one operation, up to '||' or the end of the statement
// (neither is consumed).
bool SaffronAsmParser::parseOperands(OperandVector &Operands) {
  if (getTok().is(AsmToken::EndOfStatement) ||
      getTok().is(AsmToken::PipePipe))
    return false;
  if (parseOperand(Operands))
    return true;
  while (parseOptionalToken(AsmToken::Comma))
    if (parseOperand(Operands))
      return true;
  if (getTok().isNot(AsmToken::EndOfStatement) &&
      getTok().isNot(AsmToken::PipePipe))
    return Error(getTok().getLoc(), "unexpected token in operand list");
  return false;
}

bool SaffronAsmParser::parseInstruction(ParseInstructionInfo &Info,
                                        StringRef Name, SMLoc NameLoc,
                                        OperandVector &Operands) {
  BundleRest.clear();
  // The matcher compares mnemonics case-sensitively.
  std::string Mnemonic = Name.lower();
  Operands.push_back(SaffronOperand::createToken(Mnemonic, NameLoc));

  if (Mnemonic == "pred") {
    MCRegister Reg;
    SMLoc S, E;
    if (!tryParseRegister(Reg, S, E).isSuccess())
      return Error(getTok().getLoc(), "expected a register r0-r15");
    unsigned N = getContext().getRegisterInfo()->getEncodingValue(Reg);
    if (!getContext().getRegisterInfo()->getRegClass(Saffron::GPRRegClassID).contains(Reg) ||
        N > 15)
      return Error(S, "the predicate must be one of r1-r15 (r0 = none)");
    PendingPred = N;
    if (getTok().isNot(AsmToken::EndOfStatement))
      return Error(getTok().getLoc(), "unexpected token after 'pred'");
    Lex();
    return false;
  }

  if (parseOperands(Operands))
    return true;
  while (getTok().is(AsmToken::PipePipe)) {
    Lex();
    if (getTok().isNot(AsmToken::Identifier))
      return Error(getTok().getLoc(), "expected an operation after '||'");
    SmallVector<std::unique_ptr<MCParsedAsmOperand>, 8> Ops;
    Ops.push_back(SaffronOperand::createToken(getTok().getIdentifier().lower(),
                                              getTok().getLoc()));
    Lex();
    if (parseOperands(Ops))
      return true;
    BundleRest.push_back(std::move(Ops));
  }
  if (getTok().isNot(AsmToken::EndOfStatement))
    return Error(getTok().getLoc(), "unexpected token in operand list");
  Lex();
  return false;
}

bool SaffronAsmParser::matchOperation(OperandVector &Operands, MCInst &Inst,
                                      SMLoc IDLoc, uint64_t &ErrorInfo,
                                      bool MatchingInlineAsm) {
  FeatureBitset MissingFeatures;
  unsigned Result = MatchInstructionImpl(Operands, Inst, ErrorInfo,
                                         MissingFeatures, MatchingInlineAsm);
  auto OperandLoc = [&]() {
    if (ErrorInfo != ~0ULL && ErrorInfo < Operands.size()) {
      SMLoc L = Operands[ErrorInfo]->getStartLoc();
      if (L.isValid())
        return L;
    }
    return IDLoc;
  };

  switch (Result) {
  case Match_Success:
    Inst.setLoc(IDLoc);
    return false;
  case Match_MissingFeature:
    return Error(IDLoc, "instruction requires a CPU feature not enabled");
  case Match_MnemonicFail: {
    FeatureBitset FBS = ComputeAvailableFeatures(getSTI().getFeatureBits());
    std::string Suggestion = SaffronMnemonicSpellCheck(
        ((SaffronOperand &)*Operands[0]).getToken(), FBS, 0);
    return Error(IDLoc, "unrecognized instruction mnemonic" + Suggestion);
  }
  case Match_InvalidOperand:
    if (ErrorInfo != ~0ULL && ErrorInfo >= Operands.size())
      return Error(IDLoc, "too few operands for instruction");
    return Error(OperandLoc(), "invalid operand for instruction");
  case Match_InvalidSImm24:
    return Error(OperandLoc(), "immediate must be in [-8388608, 8388607]");
  case Match_InvalidUImm24:
    return Error(OperandLoc(), "immediate must be in [-8388608, 16777215]");
  case Match_InvalidUImm8:
    return Error(OperandLoc(), "immediate must be a constant in [0, 255]");
  case Match_InvalidCtrlImm24:
    return Error(OperandLoc(), "immediate must be a constant in [0, 16777215]");
  case Match_InvalidBrTarget:
    return Error(OperandLoc(),
                 "branch target must be a label or an expression using '.'");
  }
  llvm_unreachable("unknown match result");
}

bool SaffronAsmParser::matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                                               OperandVector &Operands,
                                               MCStreamer &Out,
                                               uint64_t &ErrorInfo,
                                               bool MatchingInlineAsm) {
  if (((SaffronOperand &)*Operands[0]).getToken() == "pred") {
    Opcode = Saffron::INSTRUCTION_LIST_END;
    return false;
  }

  MCInst Inst;
  if (matchOperation(Operands, Inst, IDLoc, ErrorInfo, MatchingInlineAsm))
    return true;
  Opcode = Inst.getOpcode();
  if (BundleRest.empty() && PendingPred == 0) {
    Out.emitInstruction(Inst, getSTI());
    return false;
  }

  MCInst B;
  B.setOpcode(Saffron::BUNDLE);
  B.setLoc(IDLoc);
  B.addOperand(MCOperand::createImm(PendingPred));
  PendingPred = 0;
  SmallVector<MCInst *, 4> Ops;
  Ops.push_back(getContext().createMCInst());
  *Ops.back() = Inst;
  for (auto &Rest : BundleRest) {
    SMLoc Loc = Rest[0]->getStartLoc();
    MCInst *Op = getContext().createMCInst();
    if (matchOperation(Rest, *Op, Loc, ErrorInfo, MatchingInlineAsm))
      return true;
    Ops.push_back(Op);
  }

  unsigned NumAlu = 0;
  for (unsigned I = 0, E = Ops.size(); I != E; ++I) {
    bool IsCtrl = MII.get(Ops[I]->getOpcode()).TSFlags & 1;
    if (IsCtrl && I + 1 != E)
      return Error(Ops[I]->getLoc(), "the control operation must be the last "
                                     "operation of a bundle");
    if (!IsCtrl && ++NumAlu > 3)
      return Error(Ops[I]->getLoc(), "a bundle has only three ALU slots");
    // MCStreamer::emitInstruction only scans the top-level operands for
    // symbols; register the ones the operations use.
    for (const MCOperand &MO : *Ops[I])
      if (MO.isExpr())
        Out.visitUsedExpr(*MO.getExpr());
    B.addOperand(MCOperand::createInst(Ops[I]));
  }
  Out.emitInstruction(B, getSTI());
  return false;
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronAsmParser() {
  RegisterMCAsmParser<SaffronAsmParser> X(getTheSaffronTarget());
}
