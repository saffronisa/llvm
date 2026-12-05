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
// Not yet supported: the "pred rN" annotation and explicit multi-slot
// bundles (vasm packs those automatically).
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
    if (getParser().parseExpression(E, End))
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

bool SaffronAsmParser::parseInstruction(ParseInstructionInfo &Info,
                                        StringRef Name, SMLoc NameLoc,
                                        OperandVector &Operands) {
  // The matcher compares mnemonics case-sensitively.
  std::string Mnemonic = Name.lower();
  if (Mnemonic == "pred")
    return Error(NameLoc, "'pred' is not supported yet");
  Operands.push_back(SaffronOperand::createToken(Mnemonic, NameLoc));

  if (getTok().is(AsmToken::EndOfStatement)) {
    Lex();
    return false;
  }
  if (parseOperand(Operands))
    return true;
  while (parseOptionalToken(AsmToken::Comma))
    if (parseOperand(Operands))
      return true;
  if (getTok().isNot(AsmToken::EndOfStatement))
    return Error(getTok().getLoc(), "unexpected token in operand list");
  Lex();
  return false;
}

bool SaffronAsmParser::matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                                               OperandVector &Operands,
                                               MCStreamer &Out,
                                               uint64_t &ErrorInfo,
                                               bool MatchingInlineAsm) {
  MCInst Inst;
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
    Out.emitInstruction(Inst, getSTI());
    Opcode = Inst.getOpcode();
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

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializeSaffronAsmParser() {
  RegisterMCAsmParser<SaffronAsmParser> X(getTheSaffronTarget());
}
