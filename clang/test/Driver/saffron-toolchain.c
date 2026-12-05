// Saffron uses the bare-metal toolchain and links with ld.lld.

// RUN: %clang -### --target=saffron-unknown-elf -nostdlib -T rom.ld %s 2>&1 \
// RUN:   | FileCheck --check-prefix=LINK %s
// LINK: "-cc1" "-triple" "saffron-unknown-unknown-elf"
// LINK-SAME: "-mrelocation-model" "static"
// LINK: "{{[^"]*}}ld.lld{{(\.exe)?}}" "-Bstatic" "-m" "elf64saffron"
// LINK-SAME: "-T" "rom.ld"

// Frame pointers only at -O0.
// RUN: %clang -### --target=saffron-unknown-elf -c -O0 %s 2>&1 \
// RUN:   | FileCheck --check-prefix=FP-O0 %s
// RUN: %clang -### --target=saffron-unknown-elf -c -O2 %s 2>&1 \
// RUN:   | FileCheck --check-prefix=FP-O2 %s
// FP-O0: "-mframe-pointer=all"
// FP-O2: "-mframe-pointer=none"
