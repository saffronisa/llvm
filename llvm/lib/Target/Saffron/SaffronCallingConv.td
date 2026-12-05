//===-- SaffronCallingConv.td - Saffron callee-saved registers -*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// docs/abi.md §2. Argument assignment is written in C++
// (SaffronISelLowering.cpp) because variadic arguments always go on the
// stack and 128-bit values need aligned register pairs.
//
// ra (r1) is listed so that prologue/epilogue insertion saves it in
// functions that make calls: CALL implicitly defines r1.
//
//===----------------------------------------------------------------------===//

def CSR : CalleeSavedRegs<(add R1, (sequence "R%u", 18, 29),
                               (sequence "F%u", 16, 31))>;
