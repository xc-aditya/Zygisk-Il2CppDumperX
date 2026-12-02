//
// Minimal native crash logger.
//
// Installs signal handlers for the signals that usually mean "native
// crash" (SIGSEGV, SIGABRT, SIGBUS, SIGILL, SIGFPE, SIGTRAP) so a crash
// inside this module leaves a single, easy-to-grep logcat line plus a
// best-effort backtrace before the process goes down the normal way.
//
// It never swallows the crash: after logging it restores whatever handler
// was previously installed (debuggerd/tombstones, ART's own handler, etc.)
// and re-raises the signal, so crash reporting still behaves the same as
// it would without this file.
//

#include "crash_handler.h"
#include "log.h"
#include <atomic>
#include <cinttypes>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <cxxabi.h>
#include <dlfcn.h>
#include <unistd.h>
#include <unwind.h>

namespace {

struct HandledSignal {
    int sig;
    struct sigaction old_action{};
};

HandledSignal g_handled[] = {
        {SIGSEGV},
        {SIGABRT},
        {SIGBUS},
        {SIGILL},
        {SIGFPE},
        {SIGTRAP},
};

std::atomic<bool> g_in_handler{false};

struct BacktraceState {
    void **frames;
    int count;
    int max_frames;
};

_Unwind_Reason_Code unwind_callback(struct _Unwind_Context *context, void *arg) {
    auto *state = static_cast<BacktraceState *>(arg);
    if (state->count >= state->max_frames) {
        return _URC_END_OF_STACK;
    }
    auto pc = _Unwind_GetIP(context);
    if (pc) {
        state->frames[state->count++] = reinterpret_cast<void *>(pc);
    }
    return _URC_NO_REASON;
}

void log_backtrace() {
    constexpr int kMaxFrames = 32;
    void *frames[kMaxFrames];
    BacktraceState state{frames, 0, kMaxFrames};
    _Unwind_Backtrace(unwind_callback, &state);

    LOGE("crash backtrace (%d frames):", state.count);
    for (int i = 0; i < state.count; ++i) {
        auto pc = reinterpret_cast<uintptr_t>(frames[i]);
        const char *fname = "?";
        const char *sym = "?";
        uintptr_t offset = pc;
        char *demangled = nullptr;
        Dl_info info{};
        if (dladdr(frames[i], &info)) {
            if (info.dli_fname) {
                fname = info.dli_fname;
            }
            if (info.dli_fbase) {
                offset = pc - reinterpret_cast<uintptr_t>(info.dli_fbase);
            }
            if (info.dli_sname) {
                int status = -1;
                demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
                sym = (status == 0 && demangled) ? demangled : info.dli_sname;
            }
        }
        LOGE("  #%02d pc %08" PRIxPTR " %s (%s)", i, offset, fname, sym);
        free(demangled);
    }
}

void crash_signal_handler(int sig, siginfo_t *info, void *) {
    bool expected = false;
    if (!g_in_handler.compare_exchange_strong(expected, true)) {
        // Crashed again while already handling a crash: stop trying to be
        // clever and fall through to default behaviour immediately.
        signal(sig, SIG_DFL);
        raise(sig);
        return;
    }

    LOGE("=== native crash === signal %d (%s), fault addr %p, tid %d",
         sig, strsignal(sig), info ? info->si_addr : nullptr, gettid());
    log_backtrace();

    for (auto &h : g_handled) {
        if (h.sig == sig) {
            sigaction(sig, &h.old_action, nullptr);
            break;
        }
    }
    raise(sig);
}

} // namespace

void install_crash_handler() {
    struct sigaction sa{};
    sa.sa_sigaction = crash_signal_handler;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    for (auto &h : g_handled) {
        sigaction(h.sig, &sa, &h.old_action);
    }
    LOGI("crash handler installed");
}
