// RUN: %clang_cc1 -triple saffron-unknown-elf -emit-llvm -o - %s | FileCheck %s

// Argument and return classification (docs/abi.md §3.2-3.3 of the Saffron
// repository).

struct pair { int a, b; };
struct wide { long x, y; };
struct big { long v[5]; };
struct d1 { double x; };
struct d2 { double x, y; };
struct a16 { _Alignas(16) long x; long y; };
struct mixed { double x; long y; };
struct empty {};

// Integers narrower than 64 bits are extended according to their type.
// CHECK: define{{.*}} signext i8 @f_char(i8 noundef signext %c, i8 noundef zeroext %u, i16 noundef signext %s, i16 noundef zeroext %us, i32 noundef signext %i, i32 noundef zeroext %ui, i1 noundef zeroext %b)
char f_char(signed char c, unsigned char u, short s, unsigned short us, int i,
            unsigned ui, _Bool b) { return c; }

// CHECK: define{{.*}} i64 @f_long(i64 noundef %a, i64 noundef %b, ptr noundef %p)
long f_long(long a, unsigned long b, void *p) { return a; }

// long double is double.
// CHECK: define{{.*}} double @f_double(double noundef %x, double noundef %y)
double f_double(double x, long double y) { return x; }

// CHECK: define{{.*}} i128 @f_i128(i64 noundef %a, i128 noundef %b)
__int128 f_i128(long a, __int128 b) { return b; }

// Aggregates up to 16 bytes travel as one or two 64-bit words.
// CHECK: define{{.*}} i64 @f_pair(i64 %p.coerce)
struct pair f_pair(struct pair p) { return p; }
// CHECK: define{{.*}} [2 x i64] @f_wide([2 x i64] %w.coerce)
struct wide f_wide(struct wide w) { return w; }
// CHECK: define{{.*}} i128 @f_a16(i128 %a.coerce)
struct a16 f_a16(struct a16 a) { return a; }
// CHECK: define{{.*}} [2 x i64] @f_mixed([2 x i64] %m.coerce)
struct mixed f_mixed(struct mixed m) { return m; }

// Larger aggregates: by reference, returned through sret.
// CHECK: define{{.*}} void @f_big(ptr {{.*}}sret(%struct.big) align 8 %agg.result, ptr noundef dead_on_return %b)
struct big f_big(struct big b) { return b; }

// Structs of one or two doubles use f registers.
// CHECK: define{{.*}} double @f_d1(double %d.coerce)
struct d1 f_d1(struct d1 d) { return d; }
// CHECK: define{{.*}} { double, double } @f_d2(double %d.coerce0, double %d.coerce1)
struct d2 f_d2(struct d2 d) { return d; }

// ... unless too few are left (7 used: the pair needs 2, the single fits).
// CHECK: define{{.*}} void @f_fpr_exhausted({{.*}}double noundef %g, [2 x i64] %h.coerce, double %i.coerce)
void f_fpr_exhausted(double a, double b, double c, double d, double e,
                     double f, double g, struct d2 h, struct d1 i) {}

// CHECK: define{{.*}} void @f_empty(i32 noundef signext %x)
void f_empty(struct empty e, int x) {}

// va_arg reads 8-byte slots; large aggregates arrive as pointers.
// CHECK-LABEL: define{{.*}} i32 @f_va(i32 noundef signext %n, ...)
// CHECK: %argp.next = getelementptr inbounds i8, ptr %argp.cur, i64 8
// CHECK: load i32, ptr %argp.cur, align 8
// CHECK: getelementptr inbounds i8, ptr %argp.cur{{[0-9]+}}, i64 8
// CHECK: load double, ptr
// CHECK: getelementptr inbounds i8, ptr %argp.cur{{[0-9]+}}, i64 8
// CHECK: load ptr, ptr
int f_va(int n, ...) {
  __builtin_va_list ap;
  __builtin_va_start(ap, n);
  int r = __builtin_va_arg(ap, int);
  double d = __builtin_va_arg(ap, double);
  struct big b = __builtin_va_arg(ap, struct big);
  __builtin_va_end(ap);
  return r + (int)d + (int)b.v[0];
}
