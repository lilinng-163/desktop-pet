#pragma once

// ---------------------------------------------------------------------------
// Global low-level input hook.
//
// WH_KEYBOARD_LL / WH_MOUSE_LL are the only hook types that work from a plain
// executable without a helper DLL: Windows marshals each event to the thread
// that installed the hook, so the callback runs on this thread's own stack.
// That has two consequences this class is built around:
//
//   * The installing thread must pump messages, hence the QThread with a
//     hand-written GetMessage loop instead of an event loop.
//   * The callback runs on the hook thread, so the remapping decision and the
//     SendInput that implements it both happen there -- no hop through the UI
//     thread, and therefore no risk of blowing the low-level-hook timeout
//     (Windows silently unhooks a callback that takes too long).
//
// UI notifications do cross to the main thread, but they are rate-limited and
// travel as a queued signal, which is a non-blocking event post.
// ---------------------------------------------------------------------------

#include "MappingEngine.h"

#include <QString>
#include <QThread>

#include <atomic>

// After the Qt headers above -- HHOOK and the WM_* constants come from here.
#include "Win32Header.h"

namespace pet {

class InputHook : public QThread {
    Q_OBJECT

public:
    // The engine must outlive the hook.
    explicit InputHook(MappingEngine *engine, QObject *parent = nullptr);
    ~InputHook() override;

    // Unhooks and joins.  Safe to call more than once.
    void stop();

signals:
    // Delivered to main-thread receivers via the event loop.
    void ruleFired(const QString &name, const QString &action);
    void hookStatus(bool installed, const QString &detail);

protected:
    void run() override;

private:
    static LRESULT CALLBACK keyboardProc(int code, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK mouseProc(int code, WPARAM wParam, LPARAM lParam);

    void report(const HookOutcome &outcome);

    MappingEngine *m_engine = nullptr;
    HHOOK          m_keyboardHook = nullptr;
    HHOOK          m_mouseHook    = nullptr;

    std::atomic_bool          m_stop{false};
    std::atomic<unsigned long> m_threadId{0};

    // Only ever touched from the hook thread.
    quint32 m_lastNotifyTick = 0;
    bool    m_suppressErrorsReported = false;

    // Set for the lifetime of run(); read by the static callbacks.
    static InputHook *s_instance;
};

} // namespace pet
