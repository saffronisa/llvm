# Saffron backend

Experimental LLVM target for the Saffron ISA, as implemented by the Yardland
emulator. The ISA reference is `docs/isa.md` and the ABI / ELF spec is
`docs/abi.md`, both in the Saffron repository.

## Status

| Milestone | State |
|-----------|-------|
| M1: MC layer (assembler, disassembler, ELF writer) | done |
| M2: lld (`lld/ELF/Arch/Saffron.cpp`) | done: static linking |
| M3: code generation and clang target | not started |
| M4: crt0, compiler-rt builtins | not started |
| M5: VLIW packetizer | not started |

`LLVMInitializeSaffronTarget` is an empty stub until M3, so `llc` and clang
cannot generate Saffron code yet.

## What the MC layer does

- Every opcode Yardland executes, in vasm syntax (`add.32 r3, r4, #5`,
  `ld.8 r1, [r2 + 16]`, `beq label`). ABI register names are accepted;
  `llvm-objdump -M abi-names` prints them.
- One instruction per 32-byte bundle, laid out exactly like a solo vasm
  instruction: control ops in slot 0, ALU ops in slot 1, NOPs (opcode 0x60)
  elsewhere, SLOT_EN covering the used slot. Code padding is NOP bundles.
- `%lo24(sym)` / `%hi24(sym)` select address bits [23:0] / [47:24] for an
  `ldiu` + `ldiuh` pair.
- ELF64 little-endian, `EM_SAFFRON` (0x5AF0, private), RELA. Relocations
  `R_SAFFRON_64/32/PCREL32/IMM24/ABS_LO24/ABS_HI24/PCREL_DATA32/PCREL_DATA64`.
- The disassembler decodes any bundle, including the multi-slot bundles vasm
  packs; those print as `op1 || op2 || ...` in execution order (slots 1-3,
  then slot 0), prefixed with `pred rN %%` when the header has a predicate.

Not yet: the `pred rN` annotation and explicit multi-slot bundles in the
assembler.

## Linking

`ld.lld` links static executables (no PLT, GOT, TLS or dynamic
relocations) and checks every relocation's range and alignment. A flat ROM
image for Yardland: `yardland/tests/llvm/rom.ld` (base `0xF0000`, the reset
PC), then `llvm-objcopy -O binary`. Yardland's `test_llvm_boot` builds and
boots one.

## Build and test

```
cmake -G Ninja -S llvm -B build-saffron -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_ENABLE_ASSERTIONS=ON -DLLVM_TARGETS_TO_BUILD= \
  -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD=Saffron -DLLVM_ENABLE_PROJECTS=lld
ninja -C build-saffron llvm-mc llvm-objdump llvm-readobj llvm-objcopy
ninja -C build-saffron lld
build-saffron/bin/llvm-lit llvm/test/MC/Saffron llvm/test/MC/Disassembler/Saffron \
  lld/test/ELF/saffron-*.s
llvm/utils/saffron/vasm-parity.py --vasm ../vasm/vasmsaffron_oldstyle \
  --llvm-bin build-saffron/bin
```

`vasm-parity.py` assembles every instruction form with both assemblers and
requires identical bytes, then checks that disassembling and reassembling
gives the same bytes again.
