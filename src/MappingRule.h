#pragma once

// ---------------------------------------------------------------------------
// Data model for one keyboard / mouse remapping rule.
//
// A rule is a pair: a *trigger* (what the user does) and an *action* (what the
// pet does instead).  Rules are stored as plain data so they can be copied
// between threads cheaply and serialised to JSON without any Qt object
// machinery.
// ---------------------------------------------------------------------------

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVector>
#include <QtGlobal>

namespace pet {

// Modifier bits.  The values are deliberately identical to the Win32 MOD_*
// constants so they can be handed to RegisterHotKey-style APIs unchanged.
enum ModBit : quint32 {
    ModNone    = 0x0000,
    ModAlt     = 0x0001,
    ModControl = 0x0002,
    ModShift   = 0x0004,
    ModWin     = 0x0008,
};

enum class TriggerKind {
    Key,          // a keyboard key (optionally with modifiers)
    MouseButton,  // a mouse button (optionally with modifier keys held)
    Wheel,        // wheel up / down
};

enum class ActionKind {
    KeyChord,     // send a single key or a modifier+key chord
    MouseClick,   // click a mouse button, optionally repeatedly
    MouseMove,    // move the pointer by a relative offset
    MouseScroll,  // turn the wheel
};

// Mouse button identifiers, shared by triggers and actions.
enum MouseButton {
    MBtnLeft = 0,
    MBtnRight,
    MBtnMiddle,
    MBtnX1,       // "back" side button
    MBtnX2,       // "forward" side button
    MBtnCount,
};

struct MappingRule {
    QString name;
    bool    enabled = true;

    // --- trigger ----------------------------------------------------------
    TriggerKind trigger        = TriggerKind::Key;
    quint32     triggerVk      = 0;             // TriggerKind::Key
    int         triggerBtn     = MBtnMiddle;    // TriggerKind::MouseButton
    int         wheelDir       = 1;             // TriggerKind::Wheel, +1 up / -1 down
    quint32     mods           = ModNone;       // modifier keys that must be held
    bool        swallow        = true;          // hide the original event

    // --- action -----------------------------------------------------------
    ActionKind action       = ActionKind::KeyChord;
    quint32    actionVk     = 0;                // ActionKind::KeyChord
    quint32    actionMods   = ModNone;          // ActionKind::KeyChord
    int        clickBtn     = MBtnLeft;         // ActionKind::MouseClick
    int        clickCount   = 1;                // ActionKind::MouseClick
    int        moveDx       = 0;                // ActionKind::MouseMove
    int        moveDy       = 0;
    int        scrollAmount = 1;                // ActionKind::MouseScroll, in notches

    QJsonObject toJson() const;
    static MappingRule fromJson(const QJsonObject &obj);
};

// Rules the pet starts with, so the feature is demonstrable out of the box.
QList<MappingRule> defaultRules();

// --- naming helpers (display only; persistence always uses the raw numbers) --

struct NamedKey {
    quint32     vk;
    const char *name;
};

// Canonical, stable key list used to populate combo boxes.  Names are ASCII so
// they never depend on the system locale.
const QVector<NamedKey> &namedKeys();

QString mouseButtonName(int btn);
QString vkName(quint32 vk);
quint32 vkFromName(const QString &name, bool *ok = nullptr);

QString modifierNames(quint32 mods);
QString describeTrigger(const MappingRule &rule);
QString describeAction(const MappingRule &rule);

} // namespace pet
