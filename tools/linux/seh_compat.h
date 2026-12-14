#pragma once
// __try / __except for 32-bit builds made with clang and mingw-w64, which lack them.
// Included by force only in that build; MSVC builds never see this file.
//
// A guard links an ordinary Windows exception frame for the current thread. On an
// exception it unwinds to that frame and jumps back to the guarded function. It supports
// what this project uses: filters that always handle the exception.

// The C++ library uses the name __try for itself, so all of it must be read before we take over.
#include <deque>
#include <exception>
#include <functional>
#include <random>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>

namespace seh {

struct Guard {
    EXCEPTION_REGISTRATION_RECORD record;  // must stay first: Windows links these together
    void* jump[5];
    DWORD code;
    bool linked;

    __attribute__((always_inline)) Guard() : code(0), linked(true) {
        record.Handler = reinterpret_cast<PEXCEPTION_ROUTINE>(reinterpret_cast<void*>(&Guard::Handle));
        record.Next = reinterpret_cast<EXCEPTION_REGISTRATION_RECORD*>(__readfsdword(0));
        __writefsdword(0, reinterpret_cast<DWORD>(&record));
    }
    __attribute__((always_inline)) ~Guard() { Unlink(); }
    Guard(const Guard&) = delete;

    __attribute__((always_inline)) void Unlink() {
        if (!linked) return;
        linked = false;
        __writefsdword(0, reinterpret_cast<DWORD>(record.Next));
    }

    static EXCEPTION_DISPOSITION __cdecl Handle(EXCEPTION_RECORD* what, void* frame, CONTEXT*, void*) {
        if (what->ExceptionFlags & (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND)) return ExceptionContinueSearch;
        Guard* guard = static_cast<Guard*>(frame);
        guard->code = what->ExceptionCode;
        auto unwind = &RtlUnwind;
        // Lets guards further in clean up first. On Windows RtlUnwind comes back with EBX, ESI and
        // EDI cleared (Wine keeps them), so they are saved here, as Microsoft's own runtime does.
        __asm__ volatile(
            "pushl %%ebp\n\tpushl %%ebx\n\tpushl %%esi\n\tpushl %%edi\n\t"
            "pushl $0\n\tpushl %%ecx\n\tpushl $1f\n\tpushl %%eax\n\t"
            "call *%%edx\n"
            "1:\n\tpopl %%edi\n\tpopl %%esi\n\tpopl %%ebx\n\tpopl %%ebp\n\tcld"
            : "+a"(frame), "+c"(what), "+d"(unwind)
            :
            : "cc", "memory");
        __builtin_longjmp(guard->jump, 1);
    }
};

}  // namespace seh

#undef __try
#undef __except
#undef GetExceptionCode
#define __try if (seh::Guard seh_guard; __builtin_setjmp(seh_guard.jump) == 0)
#define __except(...) else if (seh_guard.Unlink(), (__VA_ARGS__) == EXCEPTION_EXECUTE_HANDLER)
#define GetExceptionCode() (seh_guard.code)
