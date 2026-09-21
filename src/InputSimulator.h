#pragma once

// ---------------------------------------------------------------------------
// Thin wrapper around Win32 SendInput().
//
// Everything this synthesises is tagged as injected by the OS, which is what
// lets the global hook tell our own output apart from real user input and
// avoid an infinite remap loop.
// ---------------------------------------------------------------------------

#include "MappingRule.h"

#include <QtGlobal>

namespace pet {

class InputSimulator {
public:
    // --- keyboard ---------------------------------------------------------
    static void sendKey(quint32 vk, bool down);
    static void tapKey(quint32 vk);
    // Presses mods, taps vk, releases mods in reverse order.  Modifiers that
    // are already physically held are left alone, so a chord can never release
    // a key the user is still pressing.
    static void sendChord(quint32 mods, quint32 vk);

    // --- mouse ------------------------------------------------------------
    static void mouseMoveRelative(int dx, int dy);
    static void mouseButton(int btn, bool down);
    static void mouseClick(int btn, int count = 1);
    // amount is in wheel notches: positive scrolls up, negative scrolls down.
    static void mouseScroll(int amount);

    // Executes a rule's action.  Returns false when the rule holds nothing the
    // simulator can perform, so the caller can skip it instead of swallowing
    // the trigger for no reason.
    static bool perform(const MappingRule &rule);

    // --- outcome of the most recent batch ----------------------------------
    // A batch that queues fewer events than it asked for means another process
    // has blocked our input (UIPI, or a locked workstation).  These are read
    // from a different thread than the one that sends, hence the atomics.
    static quint32 lastBatchSize();
    static bool lastCallSucceeded();
};

// Implemented in the .cpp, next to the SendInput calls it reports on.
namespace detail {
void recordBatch(quint32 sent, quint32 requested);
} // namespace detail

} // namespace pet
