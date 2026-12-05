//===-- SaffronPatterns.td - Saffron selection patterns ----*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Target DAG nodes, code generator pseudos and instruction selection
// patterns. Only i64 (GPR) and f64 (FPR) are legal types; narrower integers
// are promoted by the legalizer, so the sized (.8/.16/.32) forms are used
// only for loads and stores.
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
// Target nodes
//===----------------------------------------------------------------------===//

def SDT_SaffronCall      : SDTypeProfile<0, -1, [SDTCisVT<0, i64>]>;
def SDT_SaffronCmp       : SDTypeProfile<0, 2, [SDTCisSameAs<0, 1>]>;
def SDT_SaffronBrCC      : SDTypeProfile<0, 2, [SDTCisVT<0, OtherVT>,
                                                SDTCisVT<1, i64>]>;
def SDT_SaffronSelectCC  : SDTypeProfile<1, 3, [SDTCisSameAs<0, 1>,
                                                SDTCisSameAs<1, 2>,
                                                SDTCisVT<3, i64>]>;
def SDT_SaffronHi        : SDTypeProfile<1, 2, [SDTCisVT<0, i64>,
                                                SDTCisVT<1, i64>,
                                                SDTCisVT<2, i64>]>;
def SDT_CallSeqStart     : SDCallSeqStart<[SDTCisVT<0, i64>,
                                           SDTCisVT<1, i64>]>;
def SDT_CallSeqEnd       : SDCallSeqEnd<[SDTCisVT<0, i64>,
                                         SDTCisVT<1, i64>]>;

// Function call: chain, callee, register mask, argument registers.
def SaffronCall : SDNode<"SaffronISD::CALL", SDT_SaffronCall,
                         [SDNPHasChain, SDNPOptInGlue, SDNPOutGlue,
                          SDNPVariadic]>;
// Return: chain, then the return value registers.
def SaffronRet : SDNode<"SaffronISD::RET_GLUE", SDTNone,
                        [SDNPHasChain, SDNPOptInGlue, SDNPVariadic]>;

// Integer / FP compare; the result is FLAGS, passed on as glue.
def SaffronCmp  : SDNode<"SaffronISD::CMP", SDT_SaffronCmp, [SDNPOutGlue]>;
def SaffronFCmp : SDNode<"SaffronISD::FCMP", SDT_SaffronCmp, [SDNPOutGlue]>;
// Conditional branch on the glued FLAGS: (dest, SaffronCC::CondCode).
def SaffronBrCC : SDNode<"SaffronISD::BR_CC", SDT_SaffronBrCC,
                         [SDNPHasChain, SDNPInGlue]>;
// (true value, false value, SaffronCC::CondCode) on the glued FLAGS.
def SaffronSelectCC : SDNode<"SaffronISD::SELECT_CC", SDT_SaffronSelectCC,
                             [SDNPInGlue]>;

// Absolute address halves: LO = LDIU %lo24(sym); HI = LDIUH %hi24(sym) on
// top of it.
def SaffronLo : SDNode<"SaffronISD::LO", SDTIntUnaryOp>;
def SaffronHi : SDNode<"SaffronISD::HI", SDT_SaffronHi>;

def callseq_start : SDNode<"ISD::CALLSEQ_START", SDT_CallSeqStart,
                           [SDNPHasChain, SDNPOutGlue]>;
def callseq_end   : SDNode<"ISD::CALLSEQ_END", SDT_CallSeqEnd,
                           [SDNPHasChain, SDNPOptInGlue, SDNPOutGlue]>;

// reg + simm24 address (or a frame index).
def AddrRI : ComplexPattern<iPTR, 2, "SelectAddrRI", [frameindex], []>;

//===----------------------------------------------------------------------===//
// Pseudos
//===----------------------------------------------------------------------===//

let Defs = [R2], Uses = [R2] in {
def ADJCALLSTACKDOWN : SaffronPseudo<(outs), (ins i64imm:$amt1, i64imm:$amt2),
                                     [(callseq_start timm:$amt1, timm:$amt2)]>;
def ADJCALLSTACKUP   : SaffronPseudo<(outs), (ins i64imm:$amt1, i64imm:$amt2),
                                     [(callseq_end timm:$amt1, timm:$amt2)]>;
}

// Expanded into a branch diamond by EmitInstrWithCustomInserter.
let usesCustomInserter = 1, Uses = [FLAGS] in {
def SELECT_GPR : SaffronPseudo<(outs GPR:$dst),
                               (ins GPR:$t, GPR:$f, i64imm:$cc),
                               [(set GPR:$dst, (SaffronSelectCC GPR:$t, GPR:$f,
                                                                timm:$cc))]>;
def SELECT_FPR : SaffronPseudo<(outs FPR:$dst),
                               (ins FPR:$t, FPR:$f, i64imm:$cc),
                               [(set FPR:$dst, (SaffronSelectCC FPR:$t, FPR:$f,
                                                                timm:$cc))]>;
}

//===----------------------------------------------------------------------===//
// Constants and addresses
//===----------------------------------------------------------------------===//

def : Pat<(i64 simm24:$imm), (LDI simm24:$imm)>;
def : Pat<(i64 uimm24:$imm), (LDIU uimm24:$imm)>;
// Wider constants are built in SaffronDAGToDAGISel::selectConstant.

foreach N = [tglobaladdr, texternalsym, tconstpool, tjumptable,
             tblockaddress] in {
  def : Pat<(SaffronLo N:$sym), (LDIU N:$sym)>;
  def : Pat<(SaffronHi GPR:$lo, N:$sym), (LDIUH GPR:$lo, N:$sym)>;
}

//===----------------------------------------------------------------------===//
// Integer arithmetic and logic (64-bit forms)
//===----------------------------------------------------------------------===//

class PatRR<SDPatternOperator Op, Instruction I>
    : Pat<(Op GPR:$a, GPR:$b), (I GPR:$a, GPR:$b)>;
class PatRI<SDPatternOperator Op, Instruction I>
    : Pat<(Op GPR:$a, simm24:$imm), (I GPR:$a, simm24:$imm)>;

def : PatRR<add, ADD>;    def : PatRI<add, ADDI>;
def : PatRR<sub, SUB>;
def : PatRR<mul, MUL>;
def : PatRR<sdiv, DIV>;   def : PatRR<udiv, DIVU>;
def : PatRR<srem, MOD>;   def : PatRR<urem, MODU>;
def : PatRR<mulhs, MULH>; def : PatRR<mulhu, MULHU>;
def : PatRR<and, AND>;    def : PatRI<and, ANDI>;
def : PatRR<or, OR>;      def : PatRI<or, ORI>;
def : PatRR<xor, XOR>;    def : PatRI<xor, XORI>;
def : PatRR<shl, SHL>;    def : PatRI<shl, SHLI>;
def : PatRR<srl, SHR>;    def : PatRI<srl, SHRI>;
def : PatRR<sra, SAR>;    def : PatRI<sra, SARI>;
def : PatRR<rotl, ROL>;   def : PatRI<rotl, ROLI>;
def : PatRR<rotr, ROR>;   def : PatRI<rotr, RORI>;

def : Pat<(not GPR:$a), (NOT GPR:$a)>;
def : Pat<(ctlz GPR:$a), (CLZ GPR:$a)>;
def : Pat<(cttz GPR:$a), (CTZ GPR:$a)>;
def : Pat<(bswap GPR:$a), (BSWAP GPR:$a)>;

// Zero-extension in register: a sized ADD with #0 masks the result to its
// width (sized ALU results are zero-extended to 64 bits).
def : Pat<(and GPR:$a, 0xFFFFFFFF), (ADDI_32 GPR:$a, 0)>;
def : Pat<(and GPR:$a, 0xFFFF), (ADDI_16 GPR:$a, 0)>;

//===----------------------------------------------------------------------===//
// Loads and stores
//===----------------------------------------------------------------------===//

class LdPat<PatFrag Ld, Instruction I>
    : Pat<(i64 (Ld (AddrRI GPR:$base, memoff:$off))),
          (I GPR:$base, memoff:$off)>;
class StPat<PatFrag St, Instruction I>
    : Pat<(St GPR:$val, (AddrRI GPR:$base, memoff:$off)),
          (I GPR:$base, memoff:$off, GPR:$val)>;

def : LdPat<load, LD_OFF>;
def : LdPat<zextloadi32, LD_OFF_32>;
def : LdPat<sextloadi32, LDS_OFF_32>;
def : LdPat<extloadi32, LD_OFF_32>;
def : LdPat<zextloadi16, LD_OFF_16>;
def : LdPat<sextloadi16, LDS_OFF_16>;
def : LdPat<extloadi16, LD_OFF_16>;
def : LdPat<zextloadi8, LD_OFF_8>;
def : LdPat<sextloadi8, LDS_OFF_8>;
def : LdPat<extloadi8, LD_OFF_8>;
def : LdPat<zextloadi1, LD_OFF_8>;
def : LdPat<extloadi1, LD_OFF_8>;

def : StPat<store, ST_OFF>;
def : StPat<truncstorei32, ST_OFF_32>;
def : StPat<truncstorei16, ST_OFF_16>;
def : StPat<truncstorei8, ST_OFF_8>;

def : Pat<(f64 (load (AddrRI GPR:$base, memoff:$off))),
          (FLD GPR:$base, memoff:$off)>;
def : Pat<(store FPR:$val, (AddrRI GPR:$base, memoff:$off)),
          (FST GPR:$base, memoff:$off, FPR:$val)>;

//===----------------------------------------------------------------------===//
// Floating point (f64 only)
//===----------------------------------------------------------------------===//

def : Pat<(fadd FPR:$a, FPR:$b), (FADD FPR:$a, FPR:$b)>;
def : Pat<(fsub FPR:$a, FPR:$b), (FSUB FPR:$a, FPR:$b)>;
def : Pat<(fmul FPR:$a, FPR:$b), (FMUL FPR:$a, FPR:$b)>;
def : Pat<(fdiv FPR:$a, FPR:$b), (FDIV FPR:$a, FPR:$b)>;
def : Pat<(f64 (sint_to_fp GPR:$a)), (FCVTI GPR:$a)>;
def : Pat<(i64 (fp_to_sint FPR:$a)), (FCVTF FPR:$a)>;
def : Pat<(f64 (bitconvert GPR:$a)), (FMOVI_I2F GPR:$a)>;
def : Pat<(i64 (bitconvert FPR:$a)), (FMOVI_F2I FPR:$a)>;

//===----------------------------------------------------------------------===//
// Compares, branches, calls
//===----------------------------------------------------------------------===//

def : Pat<(SaffronCmp GPR:$a, GPR:$b), (CMP GPR:$a, GPR:$b)>;
def : Pat<(SaffronCmp GPR:$a, simm24:$imm), (CMPI GPR:$a, simm24:$imm)>;
def : Pat<(SaffronFCmp FPR:$a, FPR:$b), (FCMP FPR:$a, FPR:$b)>;

// Condition codes: keep in sync with SaffronCC::CondCode
// (MCTargetDesc/SaffronBaseInfo.h).
def : Pat<(SaffronBrCC bb:$t, (i64 0)), (BEQ bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 1)), (BNE bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 2)), (BLT bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 3)), (BGE bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 4)), (BLTU bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 5)), (BGEU bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 6)), (BMI bb:$t)>;
def : Pat<(SaffronBrCC bb:$t, (i64 7)), (BPL bb:$t)>;

def : Pat<(br bb:$t), (BRA bb:$t)>;
def : Pat<(brind GPR:$r), (JMP_REG GPR:$r)>;

def : Pat<(SaffronCall tglobaladdr:$f), (CALL tglobaladdr:$f)>;
def : Pat<(SaffronCall texternalsym:$f), (CALL texternalsym:$f)>;
def : Pat<(SaffronCall GPR:$r), (CALL_REG GPR:$r)>;

def : Pat<(SaffronRet), (RET)>;

def : Pat<(atomic_fence timm, timm), (FENCE)>;
def : Pat<(debugtrap), (TRAP 3)>;
