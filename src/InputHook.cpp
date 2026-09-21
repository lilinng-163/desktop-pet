#include "InputHook.h"

#include "Win32Header.h" // after the Qt / project headers: see the note there

#include <QDebug>
namespace pet {

InputHook *InputHook::s_instance = nullptr;

namespace {

// Snapshot of the modifier keys held right now.
quint32 snapshotModifiers()
{
    quint32 mods = ModNone;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000)
        mods |= ModControl;
    if (GetAsyncKeyState(VK_MENU) & 0x8000)
        mods |= ModAlt;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000)
        mods |= ModShift;
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000))
        mods |= ModWin;
    return mods;
}

// Anything we synthesised ourselves must be handed straight back to the system
// chain.  Without this check a rule such as "CapsLock -> Esc" would re-enter the
// hook with the injected Esc and, if a rule for Esc existed, loop forever.
inline bool isInjected(DWORD flags)
{
    return (flags & (LLKHF_INJECTED | LLKHF_LOWER_IL_INJECTED)) != 0;
}

inline bool isInjectedMouse(DWORD flags)
{
    return (flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED)) != 0;
}

} // namespace

// ---------------------------------------------------------------------------

InputHook::InputHook(MappingEngine *engine, QObject *parent)
    : QThread(parent)
    , m_engine(engine)
{
}

InputHook::~InputHook()
{
    stop();
}

void InputHook::stop()
{
    if (!isRunning())
        return;

    m_stop.store(true, std::memory_order_relaxed);

    // Wake the GetMessage loop.  PostThreadMessage needs the queue to exist;
    // run() forces it into existence before it starts looping, so by the time
    // the thread is "running" this always succeeds.
    const unsigned long tid = m_threadId.load(std::memory_order_relaxed);
    if (tid != 0)
        PostThreadMessageW(static_cast<DWORD>(tid), WM_QUIT, 0, 0);

    // Unhook from the owning thread is not required, but a bounded join keeps
    // shutdown from hanging the application.
    if (!wait(3000)) {
        qWarning("InputHook: hook thread did not stop within 3s");
        terminate();
        wait(1000);
    }
}

void InputHook::run()
{
    s_instance = this;

    // Force the thread message queue into existence so stop() can post WM_QUIT
    // even if it races with startup.
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
    m_threadId.store(static_cast<unsigned long>(GetCurrentThreadId()), std::memory_order_relaxed);

    HINSTANCE instance = GetModuleHandleW(nullptr);

    // Low-level hooks are the one hook family that may live in the executable:
    // Windows calls them on this thread rather than injecting into each
    // target process, so no helper DLL is involved.
    m_keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, &InputHook::keyboardProc, instance, 0);
    m_mouseHook    = SetWindowsHookExW(WH_MOUSE_LL, &InputHook::mouseProc, instance, 0);

    const bool ok = (m_keyboardHook != nullptr) && (m_mouseHook != nullptr);
    if (!ok) {
        const DWORD err = GetLastError();
        const QString detail = QStringLiteral("钩子安装失败 (GetLastError=%1)").arg(err);
        qWarning("InputHook: keyboard=%p mouse=%p error=%lu",
                 reinterpret_cast<void *>(m_keyboardHook),
                 reinterpret_cast<void *>(m_mouseHook),
                 static_cast<unsigned long>(err));
        if (m_keyboardHook) {
            UnhookWindowsHookEx(m_keyboardHook);
            m_keyboardHook = nullptr;
        }
        if (m_mouseHook) {
            UnhookWindowsHookEx(m_mouseHook);
            m_mouseHook = nullptr;
        }
        emit hookStatus(false, detail);
    } else {
        qInfo("InputHook: WH_KEYBOARD_LL + WH_MOUSE_LL installed on thread %lu",
              static_cast<unsigned long>(GetCurrentThreadId()));
        emit hookStatus(true, QStringLiteral("键盘与鼠标钩子已安装"));
    }

    // Message pump.  LL hooks are delivered as messages to this queue, so this
    // loop *is* the hook dispatcher -- it must never block.
    while (!m_stop.load(std::memory_order_relaxed)) {
        const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got == 0)
            break; // WM_QUIT
        if (got == -1)
            break; // error
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (m_keyboardHook) {
        UnhookWindowsHookEx(m_keyboardHook);
        m_keyboardHook = nullptr;
    }
    if (m_mouseHook) {
        UnhookWindowsHookEx(m_mouseHook);
        m_mouseHook = nullptr;
    }

    m_threadId.store(0, std::memory_order_relaxed);
    s_instance = nullptr;
}

void InputHook::report(const HookOutcome &outcome)
{
    if (!outcome.fired || outcome.rule.name.isEmpty())
        return;

    // The hook callback must return quickly or Windows drops the hook, so UI
    // feedback is rate limited: a fast typist must not be able to flood the
    // main thread's event queue from here.
    const quint32 now = GetTickCount();
    if (now - m_lastNotifyTick < 30)
        return;
    m_lastNotifyTick = now;

    // Emitted on the hook thread; Qt turns this into a queued invocation on
    // the main thread because the receiver lives there.
    emit ruleFired(outcome.rule.name, describeAction(outcome.rule));
}

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

LRESULT CALLBACK InputHook::keyboardProc(int code, WPARAM wParam, LPARAM lParam)
{
    InputHook *self = s_instance;
    if (code != HC_ACTION || self == nullptr || self->m_engine == nullptr)
        return CallNextHookEx(nullptr, code, wParam, lParam);

    const auto *kb = reinterpret_cast<KBDLLHOOKSTRUCT *>(lParam);

    // Our own synthesised input: pass it straight down the chain.
    if (isInjected(kb->flags))
        return CallNextHookEx(nullptr, code, wParam, lParam);

    const bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);

    // The on-screen keyboard wants every real keystroke, whether or not a rule
    // matches it.
    emit self->keyActivity(kb->vkCode, down);

    const HookOutcome outcome =
        self->m_engine->onKey(kb->vkCode, snapshotModifiers(), down);

    if (outcome.fired)
        self->report(outcome);

    // Returning non-zero stops the event reaching the rest of the system.
    return outcome.swallow ? 1 : CallNextHookEx(nullptr, code, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Mouse
// ---------------------------------------------------------------------------

LRESULT CALLBACK InputHook::mouseProc(int code, WPARAM wParam, LPARAM lParam)
{
    InputHook *self = s_instance;
    if (code != HC_ACTION || self == nullptr || self->m_engine == nullptr)
        return CallNextHookEx(nullptr, code, wParam, lParam);

    const auto *ms = reinterpret_cast<MSLLHOOKSTRUCT *>(lParam);
    if (isInjectedMouse(ms->flags))
        return CallNextHookEx(nullptr, code, wParam, lParam);

    HookOutcome outcome;

    switch (wParam) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
        outcome = self->m_engine->onMouseButton(MBtnLeft, snapshotModifiers(),
                                                wParam == WM_LBUTTONDOWN);
        emit self->mouseButtonActivity(MBtnLeft, wParam == WM_LBUTTONDOWN);
        break;

    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
        outcome = self->m_engine->onMouseButton(MBtnRight, snapshotModifiers(),
                                                wParam == WM_RBUTTONDOWN);
        emit self->mouseButtonActivity(MBtnRight, wParam == WM_RBUTTONDOWN);
        break;

    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
        outcome = self->m_engine->onMouseButton(MBtnMiddle, snapshotModifiers(),
                                                wParam == WM_MBUTTONDOWN);
        emit self->mouseButtonActivity(MBtnMiddle, wParam == WM_MBUTTONDOWN);
        break;

    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP: {
        // The side-button identity rides in the high word of mouseData.
        const WORD which = HIWORD(ms->mouseData);
        const int btn = (which == XBUTTON1) ? MBtnX1 : MBtnX2;
        outcome = self->m_engine->onMouseButton(btn, snapshotModifiers(),
                                                wParam == WM_XBUTTONDOWN);
        emit self->mouseButtonActivity(btn, wParam == WM_XBUTTONDOWN);
        break;
    }

    case WM_MOUSEWHEEL: {
        // Signed high word: positive is away from the user (scroll up).
        const short delta = static_cast<short>(HIWORD(ms->mouseData));
        if (delta == 0)
            return CallNextHookEx(nullptr, code, wParam, lParam);
        outcome = self->m_engine->onWheel(delta > 0 ? 1 : -1, snapshotModifiers());
        break;
    }

    default:
        // Mouse moves and every other message: nothing to map, and this path
        // runs hundreds of times a second, so bail out immediately.
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    if (outcome.fired)
        self->report(outcome);

    return outcome.swallow ? 1 : CallNextHookEx(nullptr, code, wParam, lParam);
}

} // namespace pet
