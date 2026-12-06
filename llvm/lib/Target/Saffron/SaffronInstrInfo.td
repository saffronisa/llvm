//===-- SaffronInstrInfo.td - Saffron instructions ---------*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Every opcode Yardland executes (yardland/src/types.h), with the operand
// syntax of the vasm Saffron backend (vasm/cpus/saffron/opcodes.h):
//
//   add.32  rd, rs1, rs2        add rd, rs1, #imm      (no suffix = .64)
//   ld.8    rd, [rs1]           ld.8 rd, [rs1 + off]
//   st.16   [rs1 + off], rs2    beq label              jmp rs / jmp label
//
// The vector opcodes 0x70-0x73 are not defined: Yardland raises ILL_OPCODE
// for them.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// ALU shapes
//===----------------------------------------------------------------------===//

defvar RF_INT = 0;

// rd, rs1, rs2
class ARRR<bits<8> opc, bits<2> sz, string mn, RegisterClass RD = GPR,
           RegisterClass RS = GPR, bits<5> rf = RF_INT>
    : AluInst<opc, sz, rf, (outs RD:$rd), (ins RS:$rs1, RS:$rs2),
              mn#"\t$rd, $rs1, $rs2"> {
  let imm = 0;
}

// rd, rs1, #imm
class ARRI<bits<8> opc, bits<2> sz, string mn>
    : AluInst<opc, sz, RF_INT, (outs GPR:$rd), (ins GPR:$rs1, simm24:$imm),
              mn#"\t$rd, $rs1, $imm"> {
  let rs2 = 0;
}

// rd, rs1
class ARR<bits<8> opc, bits<2> sz, string mn, RegisterClass RD = GPR,
          RegisterClass RS = GPR, bits<5> rf = RF_INT>
    : AluInst<opc, sz, rf, (outs RD:$rd), (ins RS:$rs1),
              mn#"\t$rd, $rs1"> {
  let rs2 = 0;
  let imm = 0;
}

// rd, #imm
class ARI<bits<8> opc, string mn, Operand ImmOp>
    : AluInst<opc, 0, RF_INT, (outs GPR:$rd), (ins ImmOp:$imm),
              mn#"\t$rd, $imm"> {
  let rs1 = 0;
  let rs2 = 0;
}

// rd only
class AD<bits<8> opc, string mn>
    : AluInst<opc, 0, RF_INT, (outs GPR:$rd), (ins), mn#"\t$rd"> {
  let rs1 = 0;
  let rs2 = 0;
  let imm = 0;
}

// rs1 only
class AS<bits<8> opc, string mn>
    : AluInst<opc, 0, RF_INT, (outs), (ins GPR:$rs1), mn#"\t$rs1"> {
  let rd = 0;
  let rs2 = 0;
  let imm = 0;
}

// rs1, rs2 (compare)
class ACmpRR<bits<8> opc, bits<2> sz, string mn, RegisterClass RS = GPR,
             bits<5> rf = RF_INT>
    : AluInst<opc, sz, rf, (outs), (ins RS:$rs1, RS:$rs2),
              mn#"\t$rs1, $rs2"> {
  let rd = 0;
  let imm = 0;
  let Defs = [FLAGS];
}

// rs1, #imm (compare)
class ACmpRI<bits<8> opc, bits<2> sz, string mn>
    : AluInst<opc, sz, RF_INT, (outs), (ins GPR:$rs1, simm24:$imm),
              mn#"\t$rs1, $imm"> {
  let rd = 0;
  let rs2 = 0;
  let Defs = [FLAGS];
}

// rd, [rs1]
class ALoad<bits<8> opc, bits<2> sz, string mn>
    : AluInst<opc, sz, RF_INT, (outs GPR:$rd), (ins GPR:$rs1),
              mn#"\t$rd, [$rs1]"> {
  let rs2 = 0;
  let imm = 0;
  let mayLoad = 1;
}

// rd, [rs1 + off]
class ALoadOff<bits<8> opc, bits<2> sz, string mn,
               RegisterClass RD = GPR, bits<5> rf = RF_INT>
    : AluInst<opc, sz, rf, (outs RD:$rd), (ins GPR:$rs1, memoff:$imm),
              mn#"\t$rd, [$rs1 + $imm]"> {
  let rs2 = 0;
  let mayLoad = 1;
}

// [rs1], rs2
class AStore<bits<8> opc, bits<2> sz, string mn>
    : AluInst<opc, sz, RF_INT, (outs), (ins GPR:$rs1, GPR:$rs2),
              mn#"\t[$rs1], $rs2"> {
  let rd = 0;
  let imm = 0;
  let mayStore = 1;
}

// [rs1 + off], rs2
class AStoreOff<bits<8> opc, bits<2> sz, string mn,
                RegisterClass RS = GPR, bits<5> rf = RF_INT>
    : AluInst<opc, sz, rf, (outs), (ins GPR:$rs1, memoff:$imm, RS:$rs2),
              mn#"\t[$rs1 + $imm], $rs2"> {
  let rd = 0;
  let mayStore = 1;
}

//===----------------------------------------------------------------------===//
// Size variants: name.8 / .16 / .32 and the plain name for .64.
//===----------------------------------------------------------------------===//

multiclass SzRRR<bits<8> opc, string mn> {
  def NAME : ARRR<opc, 0, mn>;
  def _32 : ARRR<opc, 1, mn#".32">;
  def _16 : ARRR<opc, 2, mn#".16">;
  def _8  : ARRR<opc, 3, mn#".8">;
}
multiclass SzRRI<bits<8> opc, string mn> {
  def NAME : ARRI<opc, 0, mn>;
  def _32 : ARRI<opc, 1, mn#".32">;
  def _16 : ARRI<opc, 2, mn#".16">;
  def _8  : ARRI<opc, 3, mn#".8">;
}
multiclass SzRR<bits<8> opc, string mn> {
  def NAME : ARR<opc, 0, mn>;
  def _32 : ARR<opc, 1, mn#".32">;
  def _16 : ARR<opc, 2, mn#".16">;
  def _8  : ARR<opc, 3, mn#".8">;
}
multiclass SzCmpRR<bits<8> opc, string mn> {
  def NAME : ACmpRR<opc, 0, mn>;
  def _32 : ACmpRR<opc, 1, mn#".32">;
  def _16 : ACmpRR<opc, 2, mn#".16">;
  def _8  : ACmpRR<opc, 3, mn#".8">;
}
multiclass SzCmpRI<bits<8> opc, string mn> {
  def NAME : ACmpRI<opc, 0, mn>;
  def _32 : ACmpRI<opc, 1, mn#".32">;
  def _16 : ACmpRI<opc, 2, mn#".16">;
  def _8  : ACmpRI<opc, 3, mn#".8">;
}
multiclass SzLoad<bits<8> opc, string mn> {
  def NAME : ALoad<opc, 0, mn>;
  def _32 : ALoad<opc, 1, mn#".32">;
  def _16 : ALoad<opc, 2, mn#".16">;
  def _8  : ALoad<opc, 3, mn#".8">;
}
multiclass SzLoadOff<bits<8> opc, string mn> {
  def NAME : ALoadOff<opc, 0, mn>;
  def _32 : ALoadOff<opc, 1, mn#".32">;
  def _16 : ALoadOff<opc, 2, mn#".16">;
  def _8  : ALoadOff<opc, 3, mn#".8">;
}
multiclass SzStore<bits<8> opc, string mn> {
  def NAME : AStore<opc, 0, mn>;
  def _32 : AStore<opc, 1, mn#".32">;
  def _16 : AStore<opc, 2, mn#".16">;
  def _8  : AStore<opc, 3, mn#".8">;
}
multiclass SzStoreOff<bits<8> opc, string mn> {
  def NAME : AStoreOff<opc, 0, mn>;
  def _32 : AStoreOff<opc, 1, mn#".32">;
  def _16 : AStoreOff<opc, 2, mn#".16">;
  def _8  : AStoreOff<opc, 3, mn#".8">;
}

// "name.64" is accepted as a spelling of the plain 64-bit form.
class Sz64Alias<string mn> : MnemonicAlias<mn#".64", mn>;

//===----------------------------------------------------------------------===//
// Data movement (ALU slot)
//===----------------------------------------------------------------------===//

defm LD     : SzLoad<0x00, "ld">;
defm LD_OFF : SzLoadOff<0x01, "ld">;
defm LDS    : SzLoad<0x02, "lds">;
defm LDS_OFF : SzLoadOff<0x03, "lds">;
defm ST     : SzStore<0x04, "st">;
defm ST_OFF : SzStoreOff<0x05, "st">;
def : Sz64Alias<"ld">;
def : Sz64Alias<"lds">;
def : Sz64Alias<"st">;

let isMoveReg = 1 in
def MOV   : ARR<0x06, 0, "mov">;
let isReMaterializable = 1, isAsCheapAsAMove = 1 in {
def LDI   : ARI<0x07, "ldi", simm24>;   // rd = sext(imm24)
def LDIU  : ARI<0x09, "ldiu", uimm24>;  // rd = zext(imm24)
}

// LDIH / LDIUH replace bits [47:24] of rd and keep the rest, so rd is both
// read and written.
class ALdiHigh<bits<8> opc, string mn, Operand ImmOp>
    : AluInst<opc, 0, RF_INT, (outs GPR:$rd), (ins GPR:$src, ImmOp:$imm),
              mn#"\t$rd, $imm"> {
  let rs1 = 0;
  let rs2 = 0;
  let Constraints = "$src = $rd";
}
def LDIH  : ALdiHigh<0x08, "ldih", simm24>;  // rd[47:24] = imm, sext bit 47
def LDIUH : ALdiHigh<0x0A, "ldiuh", uimm24>; // rd[47:24] = imm, rd[63:48] kept

//===----------------------------------------------------------------------===//
// Arithmetic, logic, shifts
//===----------------------------------------------------------------------===//

let Defs = [FLAGS] in {
defm ADD   : SzRRR<0x10, "add">;
defm ADDI  : SzRRI<0x11, "add">;
defm SUB   : SzRRR<0x12, "sub">;
defm SUBI  : SzRRI<0x13, "sub">;
defm MUL   : SzRRR<0x14, "mul">;
defm MULU  : SzRRR<0x15, "mulu">;
defm DIV   : SzRRR<0x16, "div">;
defm DIVU  : SzRRR<0x17, "divu">;
defm MOD   : SzRRR<0x18, "mod">;
defm MODU  : SzRRR<0x19, "modu">;
defm MULH  : SzRRR<0x1A, "mulh">;
defm MULHU : SzRRR<0x1B, "mulhu">;
let Uses = [FLAGS] in {
defm ADDC  : SzRRR<0x1C, "addc">;
defm SUBB  : SzRRR<0x1D, "subb">;
}
defm CLZ   : SzRR<0x1E, "clz">;
defm CTZ   : SzRR<0x1F, "ctz">;

defm AND   : SzRRR<0x20, "and">;
defm ANDI  : SzRRI<0x21, "and">;
defm OR    : SzRRR<0x22, "or">;
defm ORI   : SzRRI<0x23, "or">;
defm XOR   : SzRRR<0x24, "xor">;
defm XORI  : SzRRI<0x25, "xor">;
defm NOT   : SzRR<0x26, "not">;
defm SHL   : SzRRR<0x27, "shl">;
defm SHLI  : SzRRI<0x28, "shl">;
defm SHR   : SzRRR<0x29, "shr">;
defm SHRI  : SzRRI<0x2A, "shr">;
defm SAR   : SzRRR<0x2B, "sar">;
defm SARI  : SzRRI<0x2C, "sar">;
defm ROL   : SzRRR<0x2D, "rol">;
defm ROLI  : SzRRI<0x2E, "rol">;
defm ROR   : SzRRR<0x2F, "ror">;
defm RORI  : SzRRI<0x32, "ror">;

defm BSWAP : SzRR<0x33, "bswap">;

def BT    : ARRR<0x34, 0, "bt">;
def BTS   : ARRR<0x35, 0, "bts">;
def BTR   : ARRR<0x36, 0, "btr">;
def BTC   : ARRR<0x37, 0, "btc">;
}

defm CMP  : SzCmpRR<0x30, "cmp">;
defm CMPI : SzCmpRI<0x31, "cmp">;

foreach mn = ["add", "sub", "mul", "mulu", "div", "divu", "mod", "modu",
              "mulh", "mulhu", "addc", "subb", "clz", "ctz", "and", "or",
              "xor", "not", "shl", "shr", "sar", "rol", "ror", "bswap",
              "cmp"] in
  def : Sz64Alias<mn>;

// Block copy and compare-and-swap update their register operands in place.
let mayLoad = 1, mayStore = 1, hasSideEffects = 1 in {
def BMOV  : ARRR<0x38, 0, "bmov">;
def BMOVR : ARRR<0x39, 0, "bmovr">;
let Defs = [FLAGS] in
def CAS   : ARRR<0x3A, 0, "cas">;
}

//===----------------------------------------------------------------------===//
// Stack, FLAGS, cache, TLB and DMA (ALU slot)
//===----------------------------------------------------------------------===//

let Uses = [R2], Defs = [R2] in {
let mayStore = 1 in
def PUSH : AS<0x50, "push">;
let mayLoad = 1 in
def POP  : AD<0x51, "pop">;
}

let Uses = [FLAGS] in
def RFLAGS : AD<0x64, "rflags">;
let Defs = [FLAGS], hasSideEffects = 1 in
def WFLAGS : AS<0x65, "wflags">;

let hasSideEffects = 1 in {
// DCFLUSH [rs1], #len
def DCFLUSH : AluInst<0x67, 0, RF_INT, (outs), (ins GPR:$rs1, uimm24:$imm),
                      "dcflush\t[$rs1], $imm"> {
  let rd = 0;
  let rs2 = 0;
}
def TLBI : AS<0x68, "tlbi">;
// DMASTART rd(channel), rs1(src), rs2(dst), #len
def DMASTART : AluInst<0x69, 0, RF_INT, (outs),
                       (ins GPR:$rd, GPR:$rs1, GPR:$rs2, uimm24:$imm),
                       "dmastart\t$rd, $rs1, $rs2, $imm">;
let Defs = [FLAGS] in
def DMAWAIT : AluInst<0x6A, 0, RF_INT, (outs), (ins GPR:$rd), "dmawait\t$rd"> {
  let rs1 = 0;
  let rs2 = 0;
  let imm = 0;
}
// System registers (ISA 2026.12.0, privileged): IMM24 = SR number
// (0 CPUINFO, 1 VBASE, 2 TFBASE, 3 SCRATCH, 4 KSP).
def RSR : AluInst<0x74, 0, RF_INT, (outs GPR:$rd), (ins uimm24:$imm),
                  "rsr\t$rd, $imm"> {
  let rs1 = 0;
  let rs2 = 0;
}
def WSR : AluInst<0x75, 0, RF_INT, (outs), (ins uimm24:$imm, GPR:$rs1),
                  "wsr\t$imm, $rs1"> {
  let rd = 0;
  let rs2 = 0;
}
}

//===----------------------------------------------------------------------===//
// Floating point (ALU slot). rf_sel values follow vasm.
//===----------------------------------------------------------------------===//

def FLD : ALoadOff<0x80, 0, "fld", FPR, 6>;
def FST : AStoreOff<0x81, 0, "fst", FPR, 7>;
def FMOVI_I2F : ARR<0x82, 0, "fmovi", FPR, GPR, 0>; // bits int -> fp
def FMOVI_F2I : ARR<0x82, 0, "fmovi", GPR, FPR, 1>; // bits fp -> int
def FADD : ARRR<0x83, 0, "fadd", FPR, FPR, 1>;
def FSUB : ARRR<0x84, 0, "fsub", FPR, FPR, 1>;
def FMUL : ARRR<0x85, 0, "fmul", FPR, FPR, 1>;
def FDIV : ARRR<0x86, 0, "fdiv", FPR, FPR, 1>;
def FCMP : ACmpRR<0x87, 0, "fcmp", FPR, 1>;
def FCVTI : ARR<0x88, 0, "fcvti", FPR, GPR, 4>; // fd = (double)(int64)rs1
def FCVTF : ARR<0x89, 0, "fcvtf", GPR, FPR, 5>; // rd = (int64)fs1, truncate

// fld fd, [rs1] / fst [rs1], fs2 have no separate opcode: offset 0.
def : InstAlias<"fld\t$rd, [$rs1]", (FLD FPR:$rd, GPR:$rs1, 0)>;
def : InstAlias<"fst\t[$rs1], $rs2", (FST GPR:$rs1, 0, FPR:$rs2)>;

//===----------------------------------------------------------------------===//
// Control slot
//===----------------------------------------------------------------------===//

let isBranch = 1, isTerminator = 1, Uses = [FLAGS] in {
def BEQ  : CtrlT<0x40, "beq">;
def BNE  : CtrlT<0x41, "bne">;
def BLT  : CtrlT<0x42, "blt">;
def BGE  : CtrlT<0x43, "bge">;
def BLTU : CtrlT<0x44, "bltu">;
def BGEU : CtrlT<0x45, "bgeu">;
def BMI  : CtrlT<0x46, "bmi">;
def BPL  : CtrlT<0x47, "bpl">;
def BVS  : CtrlT<0x48, "bvs">;
def BVC  : CtrlT<0x49, "bvc">;
}

let isBranch = 1, isTerminator = 1, isBarrier = 1 in {
def BRA : CtrlT<0x4A, "bra">;
def JMP : CtrlT<0x4B, "jmp">;
let isIndirectBranch = 1 in
def JMP_REG : CtrlR<0x4C, "jmp">;
}

let isCall = 1, Defs = [R1] in {
def CALL : CtrlT<0x4D, "call", calltarget>;
def CALL_REG : CtrlR<0x4E, "call">;
}

// RET jumps to r1. The use is not modelled (as on RISC-V): r1 is callee-saved
// in the code generator and CALL defines it, so functions that make calls
// save and restore it.
let isReturn = 1, isTerminator = 1, isBarrier = 1 in
def RET : CtrlN<0x4F, "ret">;

def NOP : CtrlN<0x60, "nop">;

let hasSideEffects = 1 in {
def HLT   : CtrlN<0x61, "hlt">;
def TRAP  : CtrlInst<0x62, (outs), (ins uimm8:$imm), "trap\t$imm"> {
  bits<8> imm;
  let Inst{47-8} = 0;
  let Inst{7-0} = imm;
}
def FENCE : CtrlN<0x63, "fence">;
def ICFLUSH : CtrlN<0x66, "icflush">;
def ICFLUSH_LINE : CtrlR<0x6E, "icflush">;
def SYSCALL : CtrlInst<0x6C, (outs), (ins ctrlimm24:$imm), "syscall\t$imm"> {
  bits<24> imm;
  let Inst{47-24} = 0;
  let Inst{23-0} = imm;
}
let isReturn = 1, isTerminator = 1, isBarrier = 1 in {
def IRET   : CtrlN<0x6B, "iret">;
def SYSRET : CtrlN<0x6D, "sysret">;
}
}
