//===-- SaffronOperands.td - Saffron operand types ---------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// Operands
//===----------------------------------------------------------------------===//

class SaffronAsmOperand<string name> : AsmOperandClass {
  let Name = name;
  let RenderMethod = "addImmOperands";
  let DiagnosticType = "Invalid"#name;
}

def SImm24AsmOperand : SaffronAsmOperand<"SImm24">;
def UImm24AsmOperand : SaffronAsmOperand<"UImm24">;
def UImm8AsmOperand  : SaffronAsmOperand<"UImm8">;
def CtrlImm24AsmOperand : SaffronAsmOperand<"CtrlImm24">;
def BrTargetAsmOperand : SaffronAsmOperand<"BrTarget">;

// Signed 24-bit ALU immediate, printed with '#'. May be a symbolic
// expression (R_SAFFRON_IMM24) or %lo24()/%hi24() of one.
def simm24 : Operand<i64>, ImmLeaf<i64, [{ return isInt<24>(Imm); }]> {
  let ParserMatchClass = SImm24AsmOperand;
  let EncoderMethod = "getImm24OpValue";
  let DecoderMethod = "decodeSImm24";
  let PrintMethod = "printImm";
  let OperandType = "OPERAND_IMMEDIATE";
}

// Unsigned 24-bit ALU immediate (LDIU, LDIUH, DCFLUSH, DMASTART).
def uimm24 : Operand<i64>, ImmLeaf<i64, [{ return isUInt<24>(Imm); }]> {
  let ParserMatchClass = UImm24AsmOperand;
  let EncoderMethod = "getImm24OpValue";
  let DecoderMethod = "decodeUImm24";
  let PrintMethod = "printImm";
  let OperandType = "OPERAND_IMMEDIATE";
}

// Memory offset: a signed imm24 printed without '#'.
def memoff : Operand<i64>, ImmLeaf<i64, [{ return isInt<24>(Imm); }]> {
  let ParserMatchClass = SImm24AsmOperand;
  let EncoderMethod = "getImm24OpValue";
  let DecoderMethod = "decodeSImm24";
  let PrintMethod = "printMemOff";
  let OperandType = "OPERAND_MEMORY";
}

// TRAP vector, target[7:0]. Must be a constant.
def uimm8 : Operand<i64> {
  let ParserMatchClass = UImm8AsmOperand;
  let DecoderMethod = "decodeUImm24";
  let PrintMethod = "printImm";
  let OperandType = "OPERAND_IMMEDIATE";
}

// SYSCALL number, target[23:0]. Must be a constant.
def ctrlimm24 : Operand<i64> {
  let ParserMatchClass = CtrlImm24AsmOperand;
  let DecoderMethod = "decodeUImm24";
  let PrintMethod = "printImm";
  let OperandType = "OPERAND_IMMEDIATE";
}

// Control-slot target: byte offset from the start of the current bundle.
def brtarget : Operand<OtherVT> {
  let ParserMatchClass = BrTargetAsmOperand;
  let EncoderMethod = "getBranchTargetOpValue";
  let DecoderMethod = "decodeBranchTarget";
  let PrintMethod = "printBranchTarget";
  let OperandType = "OPERAND_PCREL";
}


// CALL target: the same encoding as brtarget, but typed i64 so that call
// patterns can place a tglobaladdr / texternalsym in it.
def calltarget : Operand<i64> {
  let ParserMatchClass = BrTargetAsmOperand;
  let EncoderMethod = "getBranchTargetOpValue";
  let DecoderMethod = "decodeBranchTarget";
  let PrintMethod = "printBranchTarget";
  let OperandType = "OPERAND_PCREL";
}
