// RUN: %clang -E -dM --target=saffron-unknown-elf -x c /dev/null | FileCheck %s

// CHECK-DAG: #define __saffron__ 1
// CHECK-DAG: #define __SAFFRON__ 1
// CHECK-DAG: #define __ELF__ 1
// CHECK-DAG: #define __LP64__ 1
// CHECK-DAG: #define __SIZEOF_POINTER__ 8
// CHECK-DAG: #define __SIZEOF_LONG__ 8
// CHECK-DAG: #define __SIZEOF_LONG_DOUBLE__ 8
// CHECK-DAG: #define __SIZEOF_INT128__ 16
// CHECK-DAG: #define __BIGGEST_ALIGNMENT__ 16
// CHECK-DAG: #define __SIZE_TYPE__ long unsigned int
// CHECK-DAG: #define __ORDER_LITTLE_ENDIAN__ 1234
// CHECK-NOT: #define __CHAR_UNSIGNED__
