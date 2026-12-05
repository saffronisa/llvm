//===-- Saffron.td - Describe the Saffron target machine ---*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Saffron is a 64-bit little-endian VLIW ISA. Code is a sequence of 32-byte
// bundles: slot 0 (control) at bytes 0-6, ALU slots 1-3 at bytes 7-27 and a
// 32-bit header at bytes 28-31. Each MCInst here is one slot operation; the
// code emitter wraps it in a full bundle. The reference is docs/isa.md in the
// Saffron repository, as implemented by the Yardland emulator.
//
//===----------------------------------------------------------------------===//

include "llvm/Target/Target.td"

include "SaffronRegisterInfo.td"
include "SaffronOperands.td"
include "SaffronInstrFormats.td"
include "SaffronInstrInfo.td"
include "SaffronPatterns.td"
include "SaffronCallingConv.td"

def SaffronInstrInfo : InstrInfo;

defm : RemapAllTargetPseudoPointerOperands<GPR>;

def : ProcessorModel<"generic", NoSchedModel, []>;

def SaffronAsmParser : AsmParser {
  let ShouldEmitMatchRegisterAltName = 1;
}

def SaffronAsmWriter : AsmWriter {
  string AsmWriterClassName = "InstPrinter";
  bit isMCAsmWriter = 1;
}

def Saffron : Target {
  let InstructionSet = SaffronInstrInfo;
  let AssemblyParsers = [SaffronAsmParser];
  let AssemblyWriters = [SaffronAsmWriter];
  let AllowRegisterRenaming = 1;
}
