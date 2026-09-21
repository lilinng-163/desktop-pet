#pragma once

// ---------------------------------------------------------------------------
// The single place where <windows.h> is pulled in.
//
// Two rules govern this file:
//
//  1. NOMINMAX must be defined before windows.h, otherwise windows.h defines
//     min/max as function-like macros and every std::min / std::max / Qt
//     container call in the translation unit turns into a syntax error.
//     Qt's own <qt_windows.h> defines NOMINMAX before including windows.h as
//     well, so whichever of the two gets there first, the result is the same.
//
//  2. Include the Qt headers of a translation unit *before* this one.  Qt
//     wants to be in control of how windows.h is configured; letting plain
//     windows.h land first is what causes the classic "Qt plus Win32" build
//     breakage.  Every .cpp in this project therefore does
//         #include "SomeQtThing.h"
//         #include "Win32Header.h"
//
// UNICODE is deliberately not defined here: every Win32 call in this project
// uses an explicit ...W name, so the generic TCHAR aliases are never needed.
// ---------------------------------------------------------------------------

#ifndef NOMINMAX
#  define NOMINMAX
#endif

#include <windows.h>
