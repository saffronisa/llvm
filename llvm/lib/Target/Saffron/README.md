# Saffron backend

Experimental LLVM target for the Saffron ISA, as implemented by the Yardland
emulator. The ISA reference is `docs/isa.md` and the ABI / ELF spec is
`docs/abi.md`, both in the Saffron repository.

## Status

| Milestone | State |
|-----------|-------|
| M1: MC layer (assembler, disassembler, ELF writer) | done |
| M2: lld (`lld/ELF/Arch/Saffron.cpp`) | done: static linking |
| M3: code generation and clang target | done: C, `-O0`..`-O3`, one instruction per bundle |
| M4: crt0, compiler-rt builtins, picolibc | done |
| M5: VLIW packetizer | not started |

## Code generation (M3)

`llc -mtriple=saffron` and `clang --target=saffron-unknown-elf` generate code
for the `docs/abi.md` calling convention:

- SelectionDAG instruction selection (`SaffronPatterns.td`,
  `SaffronISelLowering.cpp`, `SaffronISelDAGToDAG.cpp`). Legal types are
  `i64` and `f64`; `i32` and narrower are promoted, `float` is softened.
- Compares are `CMP`/`CMPI`/`FCMP` glued to a `Bcc` (`BR_CC`) or to a
  `SELECT_GPR`/`SELECT_FPR` pseudo that the custom inserter turns into a
  branch diamond. FP conditions that need two FLAGS tests (`ole`, `one`,
  `uo`, ...) are built from two single-test compares.
- Constants: `LDI`/`LDIU`, `LDIU`+`LDIH`/`LDIUH` for 48 bits, otherwise
  two halves joined with `SHL`+`OR`. Addresses: `ldiu %lo24` + `ldiuh %hi24`
  (small code model). `double` constants go through a GPR and `FMOVI`.
- Calling convention in C++ (`SaffronISelLowering.cpp`): a0-a7 / f0-f7,
  even-odd pairs for `i128`, variadic arguments on the stack, `sret`
  demotion for large returns.
- Frame lowering: 16-byte stack, ra / s0 at entry-8 / entry-16, frame
  pointer `s0` when needed, variable-sized objects. Frames must stay under
  8 MiB (imm24 offsets).
- `RuntimeLibcalls.td` has a Saffron system library (default libcall names);
  atomics beyond `FENCE` are `__atomic_*` libcalls.

clang: `clang/lib/Basic/Targets/Saffron.cpp` (LP64, signed `char`,
`long double` = `double`, `va_list` = `char *`),
`clang/lib/CodeGen/Targets/Saffron.cpp` (aggregate ABI), and the BareMetal
driver links with `ld.lld -m elf64saffron`.

```
clang --target=saffron-unknown-elf -O2 -ffreestanding -nostdlib \
  -T yardland/tests/llvm/rom.ld crt0.s prog.c -o prog.elf
llvm-objcopy -O binary prog.elf prog.bin
```

Yardland's `test_llvm_c` compiles `tests/llvm/c/*.c` this way and compares
the program's COM1 output with the same program built for the host.

Not yet: DWARF CFI, PIC, TLS, `byval` arguments, native atomics, packing
more than one instruction per bundle (M5).

## Runtime (M4)

compiler-rt builtins (generic C sources; `long double` is `double`, so no
TF sources) build standalone with the Saffron clang and install into the
resource directory, where the BareMetal driver finds them:

```
B=$PWD/build-saffron/bin
cmake -G Ninja -S compiler-rt/lib/builtins -B build-saffron-builtins \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Generic \
  -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
  -DCMAKE_C_COMPILER=$B/clang -DCMAKE_CXX_COMPILER=$B/clang++ \
  -DCMAKE_ASM_COMPILER=$B/clang -DCMAKE_C_COMPILER_TARGET=saffron-unknown-elf \
  -DCMAKE_CXX_COMPILER_TARGET=saffron-unknown-elf \
  -DCMAKE_ASM_COMPILER_TARGET=saffron-unknown-elf \
  -DCMAKE_AR=$B/llvm-ar -DCMAKE_RANLIB=$B/llvm-ranlib -DCMAKE_NM=$B/llvm-nm \
  -DCMAKE_C_FLAGS=-ffreestanding -DCOMPILER_RT_BAREMETAL_BUILD=ON \
  -DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON -DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=ON \
  -DCMAKE_DISABLE_FIND_PACKAGE_LLVM=ON \
  -DCMAKE_INSTALL_PREFIX=$PWD/build-saffron/lib/clang/23
ninja -C build-saffron-builtins install
```

picolibc (Saffron port on branch `saffron` of the picolibc checkout next to
this repository) installs into the driver's sysroot:

```
cd ../picolibc && PATH=../llvm/build-saffron/bin:$PATH meson setup build-saffron \
  --cross-file scripts/cross-clang-saffron-unknown-elf.txt -Dmultilib=false \
  -Dsemihost=false -Dthread-local-storage=false -Datomic-ungetc=false \
  -Dtests=false -Dspecsdir=none -Dbuildtype=minsize \
  -Dprefix=$PWD/../llvm/build-saffron/lib/clang-runtimes/saffron-unknown-elf \
  -Dincludedir=include -Dlibdir=lib
ninja -C build-saffron install
```

A program then links with
`clang --target=saffron-unknown-elf -nostartfiles prog.c glue.c -lcrt0-hosted -lm -T picolibc.ld`;
Yardland's `test_llvm_libc` (`tests/llvm/libc/`) is the example.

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
  -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD=Saffron -DLLVM_ENABLE_PROJECTS="clang;lld" \
  -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-unknown-linux-gnu
ninja -C build-saffron llvm-mc llvm-objdump llvm-readobj llvm-objcopy
ninja -C build-saffron lld clang llc FileCheck
build-saffron/bin/llvm-lit llvm/test/MC/Saffron llvm/test/MC/Disassembler/Saffron \
  lld/test/ELF/saffron-*.s llvm/test/CodeGen/Saffron \
  clang/test/CodeGen/saffron-abi.c clang/test/Preprocessor/saffron-target.c \
  clang/test/Driver/saffron-toolchain.c
llvm/utils/saffron/vasm-parity.py --vasm ../vasm/vasmsaffron_oldstyle \
  --llvm-bin build-saffron/bin
```

`vasm-parity.py` assembles every instruction form with both assemblers and
requires identical bytes, then checks that disassembling and reassembling
gives the same bytes again.
