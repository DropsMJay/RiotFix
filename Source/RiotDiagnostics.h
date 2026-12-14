/*
 * RiotDiagnostics - crash log, minidump and process memory report
 *
 * Licence: MIT
 */
#ifndef RiotDiagnosticsHeader
#define RiotDiagnosticsHeader



/* 0.6.57e: what a RiotFix pass was doing when the game crashed (NULL when none is running); the crash log prints it. Set it before a Direct3D call that may be the one. */
extern const char *volatile RiotCrashStep;
/* Logs whether the exe is Large Address Aware and the process memory at start-up. */
void RiotDiagnosticsLogStartup(void);
/* Logs free addresses, the largest free block and private bytes (current and peak) of the process. */
void RiotDiagnosticsLogMemory(const char *When);
/* Installs the exception handlers when [Debug] CrashLog=1 (the default). */
void RiotDiagnosticsApply(void);
void RiotWatchScreenText(void);

/* ---------------------------------------------------------------- Which files the game opens (was RiotFiles.h) */
/* [Debug] LogFiles=1: every file the game opens (and how it is read) is written to RiotFix.log. */
void RiotFilesApply(void);

/* ---------------------------------------------------------------- Who writes the display size and flags (was RiotTrap.h) */
/* [Debug] WatchSize=1: every write to the game's display width and display flags is logged, with the address of the writing
 * instruction and the top of the stack (the page that holds it is made read-only and each write is stepped over).
 * The Suffering only. */
void RiotTrapApply(void);

#endif
