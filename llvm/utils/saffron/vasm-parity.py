#!/usr/bin/env python3
"""Check that llvm-mc encodes Saffron instructions exactly like vasm.

Generates one assembly file that uses every instruction form, assembles it
with the vasm Saffron backend (vasmsaffron_oldstyle -Fbin) and with llvm-mc
(ELF, then llvm-objcopy -O binary), and compares the bytes. Each instruction
gets its own label, which stops the vasm bundler from packing it, so both
sides produce one instruction per 32-byte bundle.

The disassembler is checked too: the llvm-mc output is disassembled with
llvm-mc --disassemble, reassembled, and compared again.

Usage:
  vasm-parity.py --vasm PATH/vasmsaffron_oldstyle --llvm-bin BUILD/bin

Outputs are written to a new temporary directory, which is printed and kept.
Exit status is 0 when everything matches.
"""
import argparse
import itertools
import os
import subprocess
import sys
import tempfile


def generate():

    SIZES = ["", ".8", ".16", ".32", ".64"]
    RRR = ["add", "sub", "mul", "mulu", "div", "divu", "mod", "modu", "mulh",
           "mulhu", "addc", "subb", "and", "or", "xor", "shl", "shr", "sar",
           "rol", "ror"]
    RRI = ["add", "sub", "and", "or", "xor", "shl", "shr", "sar", "rol", "ror"]
    RR = ["clz", "ctz", "not", "bswap"]
    NOSZ_RRR = ["bt", "bts", "btr", "btc", "bmov", "bmovr", "cas"]
    BR = ["beq", "bne", "blt", "bge", "bltu", "bgeu", "bmi", "bpl", "bvs", "bvc",
          "bra", "jmp", "call"]

    lines = []
    regs = itertools.cycle(["r0", "r1", "r5", "r31", "a0", "t6", "s11", "sp",
                            "fp", "at", "zero", "ra", "R7", "tp"])
    imms = itertools.cycle(["#0", "#1", "#-1", "#8388607", "#-8388608", "#0x1234",
                            "42", "#-77"])

    def r():
        return next(regs)

    def i():
        return next(imms)

    for m in RRR:
        for s in SIZES:
            lines.append(f"{m}{s} {r()}, {r()}, {r()}")
    for m in RRI:
        for s in SIZES:
            lines.append(f"{m}{s} {r()}, {r()}, {i()}")
    for m in RR:
        for s in SIZES:
            lines.append(f"{m}{s} {r()}, {r()}")
    for s in SIZES:
        lines.append(f"cmp{s} {r()}, {r()}")
        lines.append(f"cmp{s} {r()}, {i()}")
        for m in ["ld", "lds"]:
            lines.append(f"{m}{s} {r()}, [{r()}]")
            lines.append(f"{m}{s} {r()}, [{r()} + 16]")
            lines.append(f"{m}{s} {r()}, [{r()} + -8]")
        lines.append(f"st{s} [{r()}], {r()}")
        lines.append(f"st{s} [{r()} + 1000], {r()}")
    for m in NOSZ_RRR:
        lines.append(f"{m} {r()}, {r()}, {r()}")
    lines += [
        "mov r3, r4", "mov a0, sp",
        "ldi r3, #-5", "ldi r9, #8388607", "ldih r3, #0x7fffff",
        "ldiu r4, #0xffffff", "ldiu r4, #12", "ldiuh r4, #0xabcdef",
        "push r5", "pop r6", "push ra", "pop fp",
        "rflags r7", "wflags r8",
        "dcflush [r9], #64", "dcflush [r0], #0",
        "tlbi r10", "tlbi r0",
        "dmastart r1, r2, r3, #4096",
        "dmawait r2",
        "rsr r5, #0", "rsr tp, #4", "wsr #1, r6", "wsr #3, at",
        "fld f1, [r3]", "fld f31, [sp + 24]", "fld f2, [r4 + -16]",
        "fst [r3], f1", "fst [fp + 8], f30",
        "fmovi f3, r4", "fmovi r5, f6",
        "fadd f1, f2, f3", "fsub f4, f5, f6", "fmul f7, f8, f9",
        "fdiv f10, f11, f12", "fcmp f13, f14",
        "fcvti f15, r16", "fcvtf r17, f18",
        "nop", "hlt", "trap #0", "trap #255", "fence", "ret",
        "icflush", "icflush r12", "iret", "sysret",
        "syscall #0", "syscall #0x123456",
        "jmp r5", "call r6", "jmp ra",
    ]

    out = ["back:", "\tnop"]
    for n, l in enumerate(lines):
        out.append(f"L{n}:")
        out.append("\t" + l)
    # Branches: backward to "back", forward to "fwd", and to self.
    for n, b in enumerate(BR):
        out.append(f"B{n}:")
        out.append(f"\t{b} back")
        out.append(f"F{n}:")
        out.append(f"\t{b} fwd")
        out.append(f"X{n}:")
        out.append(f"\t{b} X{n}")
    out.append("fwd:")
    out.append("\thlt")
    return "\n".join(out) + "\n"


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit(f"failed: {' '.join(cmd)}\n{r.stdout}{r.stderr}")
    return r.stdout


def mc_to_bin(llvm_bin, src, obj, out):
    run([os.path.join(llvm_bin, "llvm-mc"), "-triple=saffron", "-filetype=obj",
         src, "-o", obj])
    run([os.path.join(llvm_bin, "llvm-objcopy"), "-O", "binary",
         "--only-section=.text", obj, out])
    with open(out, "rb") as f:
        return f.read()


def first_difference(a, b):
    for i, (x, y) in enumerate(zip(a, b)):
        if x != y:
            return i
    return min(len(a), len(b))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--vasm", required=True, help="vasmsaffron_oldstyle binary")
    ap.add_argument("--llvm-bin", required=True, help="LLVM build bin directory")
    args = ap.parse_args()

    work = tempfile.mkdtemp(prefix="saffron-parity-")
    src = os.path.join(work, "all.s")
    with open(src, "w") as f:
        f.write(generate())
    n_insts = sum(1 for l in open(src) if l.startswith("\t"))

    vasm_out = os.path.join(work, "vasm.bin")
    run([args.vasm, "-Fbin", "-quiet", "-o", vasm_out, src])
    with open(vasm_out, "rb") as f:
        vasm = f.read()
    mc = mc_to_bin(args.llvm_bin, src, os.path.join(work, "mc.o"),
                   os.path.join(work, "mc.bin"))

    ok = True
    if mc != vasm:
        off = first_difference(mc, vasm)
        print(f"MISMATCH llvm-mc vs vasm at byte {off:#x} (bundle {off // 32}); "
              f"sizes {len(mc)} / {len(vasm)}")
        ok = False
    else:
        print(f"llvm-mc == vasm: {n_insts} instructions, {len(mc)} bytes")

    hexfile = os.path.join(work, "mc.hex")
    with open(hexfile, "w") as f:
        f.write(" ".join(f"0x{b:02x}" for b in mc) + "\n")
    dis = run([os.path.join(args.llvm_bin, "llvm-mc"), "-triple=saffron",
               "--disassemble", hexfile])
    dis_src = os.path.join(work, "dis.s")
    with open(dis_src, "w") as f:
        f.write(dis)
    again = mc_to_bin(args.llvm_bin, dis_src, os.path.join(work, "dis.o"),
                      os.path.join(work, "dis.bin"))
    if again != mc:
        off = first_difference(again, mc)
        print(f"MISMATCH after disassemble/reassemble at byte {off:#x}")
        ok = False
    else:
        print("disassemble -> reassemble: identical")

    print(f"files in {work}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
