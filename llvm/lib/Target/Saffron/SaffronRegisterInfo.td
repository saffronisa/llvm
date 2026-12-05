//===-- SaffronRegisterInfo.td - Saffron register definitions -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Integer registers r0-r31 (ABI names from docs/abi.md) and FP registers
// f0-f31. r0 reads as zero. r1 (ra) and r2 (sp) are used implicitly by
// CALL/RET and PUSH/POP.
//
//===----------------------------------------------------------------------===//

let Namespace = "Saffron" in {
  def ABIRegAltName : RegAltNameIndex;
}

class SaffronReg<bits<5> num, string n, list<string> alt = []>
    : Register<n, alt> {
  field bits<5> Num = num;
  let HWEncoding{4-0} = num;
  let Namespace = "Saffron";
  let RegAltNameIndices = !if(!empty(alt), [], [ABIRegAltName]);
}

defvar IntABINames = ["zero", "ra", "sp",
                      "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                      "t0", "t1", "t2", "t3", "t4", "t5", "t6",
                      "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
                      "s8", "s9", "s10", "s11",
                      "tp", "at"];

foreach i = 0-31 in
  def R#i : SaffronReg<i, "r"#i, [IntABINames[i]]>, DwarfRegNum<[i]>;

foreach i = 0-31 in
  def F#i : SaffronReg<i, "f"#i>, DwarfRegNum<[!add(i, 32)]>;

// FLAGS is not addressable by any instruction field; it is read and written
// implicitly (CMP, Bcc, ADDC, RFLAGS, WFLAGS, ...).
def FLAGS : SaffronReg<0, "flags">;

def GPR : RegisterClass<"Saffron", [i64], 64, (sequence "R%u", 0, 31)>;
def FPR : RegisterClass<"Saffron", [f64], 64, (sequence "F%u", 0, 31)>;
def CCR : RegisterClass<"Saffron", [i64], 64, (add FLAGS)> {
  let CopyCost = -1;
  let isAllocatable = 0;
}
