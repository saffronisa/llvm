//===-- SaffronInstrFormats.td - Saffron slot formats ------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Each instruction is one 56-bit slot operation, held in the low 56 bits of
// a 64-bit Inst field. Size is the slot size (7 bytes); the code emitter
// always produces a whole 32-byte bundle (the active slot plus NOP slots and
// the header), so code size is 32 bytes per instruction.
//
// Control slot (slot 0):
//   [55:48] opcode  [47:43] reg  [42:32] reserved (0)  [31:0] target
//   target is a byte offset from the start of the current bundle.
//
// ALU slot (slots 1-3):
//   [55:48] opcode  [47:43] rd  [42:38] rs1  [37:33] rs2  [32:28] rf_sel
//   [27:4]  imm24   [3:2] 0     [1:0] size (0=64, 1=32, 2=16, 3=8)
//
//===----------------------------------------------------------------------===//

class SaffronInst<dag outs, dag ins, string asmstr, list<dag> pattern = []>
    : Instruction {
  field bits<64> Inst;
  field bits<64> SoftFail = 0;

  // TSFlags{0}: 1 = control-slot operation (slot 0), 0 = ALU slot.
  bit IsCtrl = 0;
  let TSFlags{0} = IsCtrl;

  let Namespace = "Saffron";
  let Size = 7;
  let OutOperandList = outs;
  let InOperandList = ins;
  let AsmString = asmstr;
  let Pattern = pattern;
  let hasSideEffects = 0;
  let mayLoad = 0;
  let mayStore = 0;

  let Inst{63-56} = 0;
}

//===----------------------------------------------------------------------===//
// Control slot
//===----------------------------------------------------------------------===//

class CtrlInst<bits<8> opc, dag outs, dag ins, string asmstr>
    : SaffronInst<outs, ins, asmstr> {
  let DecoderNamespace = "Ctrl";
  let IsCtrl = 1;
  let Inst{55-48} = opc;
}

// No operands: all other bits zero.
class CtrlN<bits<8> opc, string asmstr>
    : CtrlInst<opc, (outs), (ins), asmstr> {
  let Inst{47-0} = 0;
}

// Register in the reg field (JMP rs, CALL rs, ICFLUSH rs).
class CtrlR<bits<8> opc, string asmstr>
    : CtrlInst<opc, (outs), (ins GPR:$rs), asmstr#"\t$rs"> {
  bits<5> rs;
  let Inst{47-43} = rs;
  let Inst{42-0} = 0;
}

// PC-relative 32-bit target.
class CtrlT<bits<8> opc, string asmstr, Operand TargetOp = brtarget>
    : CtrlInst<opc, (outs), (ins TargetOp:$target), asmstr#"\t$target"> {
  bits<32> target;
  let Inst{47-32} = 0;
  let Inst{31-0} = target;
}

//===----------------------------------------------------------------------===//
// ALU slot
//===----------------------------------------------------------------------===//

class AluInst<bits<8> opc, bits<2> sz, bits<5> rfsel, dag outs, dag ins,
              string asmstr>
    : SaffronInst<outs, ins, asmstr> {
  let DecoderNamespace = "Alu";

  // Each shape class binds the fields it uses to operands of the same name
  // and sets the rest to zero.
  bits<5> rd;
  bits<5> rs1;
  bits<5> rs2;
  bits<24> imm;

  let Inst{55-48} = opc;
  let Inst{47-43} = rd;
  let Inst{42-38} = rs1;
  let Inst{37-33} = rs2;
  let Inst{32-28} = rfsel;
  let Inst{27-4} = imm;
  let Inst{3-2} = 0;
  let Inst{1-0} = sz;
}

//===----------------------------------------------------------------------===//
// Code generator pseudo-instructions (never encoded)
//===----------------------------------------------------------------------===//

class SaffronPseudo<dag outs, dag ins, list<dag> pattern = []>
    : Instruction {
  let Namespace = "Saffron";
  let OutOperandList = outs;
  let InOperandList = ins;
  let AsmString = "";
  let Pattern = pattern;
  let isPseudo = 1;
  let isCodeGenOnly = 1;
  let Size = 0;
  let hasSideEffects = 0;
  let mayLoad = 0;
  let mayStore = 0;
}
