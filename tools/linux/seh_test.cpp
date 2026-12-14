// Build and run: see docs/building.md. With "windows" as argument, RtlUnwind clears registers as on Windows.
#include <cstdio>
#include <string>

#include "windows_unwind.h"

__attribute__((noinline)) bool Read(int* p, int* out, DWORD* code) {
    __try { *out = *p; return true; } __except (*code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__attribute__((noinline)) int Nested(int* p) {
    int v = 1;
    __try { DWORD c; int x = 0; if (Read(p, &x, &c)) v += 10; v += 2; *p = 5; v += 100; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 1000; }
    return v;
}
typedef void (WINAPI *Missing)();
__attribute__((noinline)) bool Raise() { __try { RaiseException(0xC06D007E, 0, 0, nullptr); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
int main(int count, char**) {
    if (count > 1) UnwindLikeWindows();
    DWORD top = __readfsdword(0); int good = 7, out = 0; DWORD code = 0; int fails = 0;
    for (int i = 0; i < 20000; ++i) {
        if (!Read(&good, &out, &code) || out != 7) ++fails;
        if (Read((int*)0x10, &out, &code) || code != 0xC0000005) ++fails;
        good = 7; if (Nested(&good) != 113) ++fails; good = 7;
        if (Nested((int*)4) != 1000) ++fails;
        if (Raise()) ++fails;
        if (__readfsdword(0) != top) ++fails;
    }
    printf("fails %d\n", fails); return fails != 0;
}
