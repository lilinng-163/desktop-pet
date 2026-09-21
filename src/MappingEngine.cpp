#include "MappingEngine.h"

#include "InputSimulator.h"

#include "Win32Header.h" // after the Qt / project headers: see the note there

namespace pet {

namespace {

// The modifier bit that a trigger key *is*.  A rule whose trigger is Ctrl
// itself must not also require "Ctrl held", because by the time the hook sees
// the key-down, GetAsyncKeyState already reports Ctrl as down -- and the rule
// could then never match.
quint32 selfModifierBit(quint32 vk)
{
    switch (vk) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
        return ModShift;
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
        return ModControl;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
        return ModAlt;
    case VK_LWIN:
    case VK_RWIN:
        return ModWin;
    default:
        return ModNone;
    }
}

} // namespace

// A rule whose action holds nothing to perform must be skipped rather than
// swallowed -- otherwise it would silently eat the user's input and do nothing.
// Shared with the dry-run path so tests exercise the same viability rules.
static bool actionIsViable(const MappingRule &rule)
{
    switch (rule.action) {
    case ActionKind::KeyChord:
        return rule.actionVk != 0;
    case ActionKind::MouseClick:
        return true;
    case ActionKind::MouseMove:
        return rule.moveDx != 0 || rule.moveDy != 0;
    case ActionKind::MouseScroll:
        return rule.scrollAmount != 0;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------

void MappingEngine::setEnabled(bool on)
{
    QMutexLocker lock(&m_mutex);
    m_enabled = on;
    if (!on) {
        m_heldKeys.clear();
        m_heldButtons.clear();
    }
}

bool MappingEngine::isEnabled() const
{
    QMutexLocker lock(&m_mutex);
    return m_enabled;
}

void MappingEngine::setSuspended(bool on)
{
    QMutexLocker lock(&m_mutex);
    m_suspended = on;
    if (on) {
        m_heldKeys.clear();
        m_heldButtons.clear();
    }
}

bool MappingEngine::isSuspended() const
{
    QMutexLocker lock(&m_mutex);
    return m_suspended;
}

void MappingEngine::setRules(const QList<MappingRule> &rules)
{
    QMutexLocker lock(&m_mutex);
    m_rules = rules;
    m_heldKeys.clear();
    m_heldButtons.clear();
}

QList<MappingRule> MappingEngine::rules() const
{
    QMutexLocker lock(&m_mutex);
    return m_rules;
}

void MappingEngine::setDryRun(bool on)
{
    QMutexLocker lock(&m_mutex);
    m_dryRun = on;
}

bool MappingEngine::isDryRun() const
{
    QMutexLocker lock(&m_mutex);
    return m_dryRun;
}

// ---------------------------------------------------------------------------
// Matching
// ---------------------------------------------------------------------------

bool MappingEngine::matches(const MappingRule &rule, TriggerKind kind,
                            quint32 vk, int btn, int dir, quint32 mods)
{
    if (!rule.enabled || rule.trigger != kind)
        return false;

    quint32 selfBit = ModNone;

    switch (kind) {
    case TriggerKind::Key:
        if (rule.triggerVk == 0 || rule.triggerVk != vk)
            return false;
        selfBit = selfModifierBit(vk);
        break;

    case TriggerKind::MouseButton:
        if (rule.triggerBtn != btn)
            return false;
        break;

    case TriggerKind::Wheel:
        if (rule.wheelDir != dir)
            return false;
        break;
    }

    // Exact match, ignoring the bit belonging to the trigger key itself.
    // "Requires" semantics would let a plain "C -> X" rule fire on Ctrl+C,
    // which is never what a remapper should do.
    const quint32 required = rule.mods & ~selfBit;
    const quint32 actual   = mods & ~selfBit;
    return required == actual;
}

HookOutcome MappingEngine::evaluate(TriggerKind kind, quint32 vk, int btn,
                                    int dir, quint32 mods)
{
    HookOutcome outcome;
    for (const MappingRule &rule : m_rules) {
        if (!matches(rule, kind, vk, btn, dir, mods))
            continue;
        if (!actionIsViable(rule))
            continue;
        if (!m_dryRun && !InputSimulator::perform(rule))
            continue;

        outcome.fired   = true;
        outcome.swallow = rule.swallow;
        outcome.rule    = rule;
        return outcome;
    }
    return outcome;
}

// ---------------------------------------------------------------------------
// Hook-thread entry points
// ---------------------------------------------------------------------------

HookOutcome MappingEngine::onKey(quint32 vk, quint32 mods, bool down)
{
    QMutexLocker lock(&m_mutex);

    HookOutcome outcome;

    if (!m_enabled || m_suspended) {
        // Stay coherent: a key swallowed before the engine was turned off must
        // not leave a stuck entry behind.
        if (!down)
            m_heldKeys.remove(vk);
        return outcome;
    }

    if (down) {
        outcome = evaluate(TriggerKind::Key, vk, -1, 0, mods);
        if (outcome.fired && outcome.swallow)
            m_heldKeys.insert(vk);
        return outcome;
    }

    // Key up: swallow it only if we swallowed the matching key down.
    if (m_heldKeys.remove(vk))
        outcome.swallow = true;
    return outcome;
}

HookOutcome MappingEngine::onMouseButton(int btn, quint32 mods, bool down)
{
    QMutexLocker lock(&m_mutex);

    HookOutcome outcome;

    if (!m_enabled || m_suspended) {
        if (!down)
            m_heldButtons.remove(btn);
        return outcome;
    }

    if (down) {
        outcome = evaluate(TriggerKind::MouseButton, 0, btn, 0, mods);
        if (outcome.fired && outcome.swallow)
            m_heldButtons.insert(btn);
        return outcome;
    }

    if (m_heldButtons.remove(btn))
        outcome.swallow = true;
    return outcome;
}

HookOutcome MappingEngine::onWheel(int dir, quint32 mods)
{
    QMutexLocker lock(&m_mutex);

    HookOutcome outcome;
    if (!m_enabled || m_suspended)
        return outcome;

    // Wheel events are momentary -- there is no matching "up" to swallow.
    return evaluate(TriggerKind::Wheel, 0, -1, dir, mods);
}

} // namespace pet
