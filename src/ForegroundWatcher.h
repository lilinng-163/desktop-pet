#pragma once

// ---------------------------------------------------------------------------
// What the user is currently looking at.
//
// The pet should get out of the way of a fullscreen video or a game, but it
// must stay put in a fullscreen editor or terminal -- watching the paws is the
// whole point there.  Distinguishing the two needs two signals, because neither
// one alone is enough:
//
//   * the foreground process name, which is the only thing that identifies an
//     Electron editor (VS Code's focused child is a render widget, not an edit
//     control, so the control check never sees it);
//   * whether the focused control actually accepts text, which is the only
//     thing that identifies "a window you are typing into" in general -- any
//     app with a focused text field, without needing to be on a list.
// ---------------------------------------------------------------------------

#include <QString>
#include <QStringList>

namespace pet {

struct ForegroundState {
    QString processName;   // base name, lower case, e.g. "code.exe"
    QString windowClass;
    QString windowTitle;
    bool    fullscreen = false;
    bool    typing     = false; // the focused control accepts text
};

// One poll of the foreground window.  Cheap enough to call a few times a second.
ForegroundState queryForeground();

// True when the pet should get out of the way.
bool shouldYieldToForeground(const ForegroundState &state, const QStringList &typingApps);

// Editors, IDEs, terminals and anything else where the user is likely to be
// typing.  Shipped as the default for the config file's "typingApps" list, so
// it can be extended without a rebuild.
QStringList defaultTypingApps();

} // namespace pet
