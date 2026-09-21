#pragma once

// ---------------------------------------------------------------------------
// Rule matching.
//
// The engine is called from the global hook thread, so it is deliberately
// lock-based rather than signal/slot based: the hook callback must return in
// well under the Windows low-level-hook timeout, and a queued signal hop would
// put the action's latency at the mercy of the UI thread's event loop.
//
// Rule storage is guarded by a mutex; the UI thread swaps the whole list in
// one go, and the hook thread reads it in place.
// ---------------------------------------------------------------------------

#include "MappingRule.h"

#include <QList>
#include <QMutex>
#include <QSet>

namespace pet {

// What the hook should do with the event it just observed.
struct HookOutcome {
    bool        swallow = false; // hide the original event from other apps
    bool        fired   = false; // a rule ran
    MappingRule rule;            // the rule that ran, for UI feedback
};

class MappingEngine {
public:
    void setEnabled(bool on);
    bool isEnabled() const;

    // While the rule editor is open its own keystrokes must reach the dialog,
    // not the remapper -- otherwise the user cannot type the keys they are
    // trying to configure.
    void setSuspended(bool on);
    bool isSuspended() const;

    void setRules(const QList<MappingRule> &rules);
    QList<MappingRule> rules() const;

    // Resolve rules without actually synthesising anything.  Used by --selftest
    // to verify the matching semantics on a machine nobody is sitting at.
    void setDryRun(bool on);
    bool isDryRun() const;

    // --- called on the hook thread ---------------------------------------

    // `mods` is a snapshot of the modifier keys held at the moment of the
    // event.  Returning a HookOutcome rather than a bool lets the caller
    // distinguish "no rule matched" from "a rule ran but did not swallow".
    HookOutcome onKey(quint32 vk, quint32 mods, bool down);
    HookOutcome onMouseButton(int btn, quint32 mods, bool down);
    HookOutcome onWheel(int dir, quint32 mods);

private:
    HookOutcome evaluate(TriggerKind kind, quint32 vk, int btn, int dir, quint32 mods);
    static bool matches(const MappingRule &rule, TriggerKind kind,
                        quint32 vk, int btn, int dir, quint32 mods);

    mutable QMutex     m_mutex;
    QList<MappingRule> m_rules;
    bool               m_enabled   = true;
    bool               m_suspended = false;
    bool               m_dryRun    = false;

    // Triggers that were swallowed on the way down and whose matching release
    // must be swallowed too.  Without this a remapped key leaks a stray key-up
    // into whichever application has focus.
    QSet<quint32> m_heldKeys;
    QSet<int>     m_heldButtons;
};

} // namespace pet
