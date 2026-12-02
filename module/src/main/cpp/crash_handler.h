#ifndef ZYGISK_IL2CPPDUMPER_CRASH_HANDLER_H
#define ZYGISK_IL2CPPDUMPER_CRASH_HANDLER_H

// Installs signal handlers (SIGSEGV/SIGABRT/SIGBUS/SIGILL/SIGFPE/SIGTRAP)
// that log a tag + signal + backtrace line before the crash proceeds, so a
// crash inside this module always leaves a grep-able trace in logcat.
void install_crash_handler();

#endif //ZYGISK_IL2CPPDUMPER_CRASH_HANDLER_H
