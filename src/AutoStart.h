#pragma once

// ---------------------------------------------------------------------------
// The per-user "start with Windows" entry.
//
// It lives in HKCU\...\CurrentVersion\Run, which is the same place the
// installer writes and the same place Task Manager's Startup tab shows, so
// toggling it from the tray menu and from the installer stay in agreement.
// ---------------------------------------------------------------------------

#include <QString>

namespace pet {

// What is registered right now, quotes and all; empty when nothing is.
QString autoStartCommand();

// True only when the entry exists *and* points at this executable -- an entry
// left behind by a copy the user has since moved must not light the checkbox up.
bool isAutoStartEnabled();

// Writes or removes the entry.  Returns false if the registry refused.
bool setAutoStartEnabled(bool enabled);

} // namespace pet
