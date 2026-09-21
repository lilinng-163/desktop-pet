#include "InputSimulator.h"

#include "Win32Header.h" // after the Qt headers: see the note in that file

#include <atomic>

namespace pet {

namespace {

std::atomic<quint32> g_lastBatchSize{0};
std::atomic<bool>    g_lastCallSucceeded{false};

// Keys that live in the "extended" block on a 101-key keyboard.  SendInput
// needs to be told about them, otherwise the target application receives the
// numpad scancode instead (Left becomes Num4, and so on).
bool isExtendedKey(quint32 vk)
{
    switch (vk) {
    case VK_RMENU:      // Right Alt
    case VK_RCONTROL:   // Right Ctrl
    case VK_INSERT:
    case VK_DELETE:
    case VK_HOME:
    case VK_END:
    case VK_PRIOR:      // Page Up
    case VK_NEXT:       // Page Down
    case VK_LEFT:
    case VK_UP:
    case VK_RIGHT:
    case VK_DOWN:
    case VK_NUMLOCK:
    case VK_DIVIDE:     // Numpad /
    case VK_SNAPSHOT:   // Print Screen
    case VK_LWIN:
    case VK_RWIN:
    case VK_APPS:
        return true;
    default:
        return false;
    }
}

// Records the outcome of a SendInput batch so callers can surface a failure
// instead of silently doing nothing.
void submit(INPUT *events, UINT count)
{
    const UINT sent = SendInput(count, events, sizeof(INPUT));
    detail::recordBatch(sent, count);
}

bool isPhysicallyDown(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

quint32 modifierVk(quint32 bit)
{
    switch (bit) {
    case ModControl: return VK_CONTROL;
    case ModAlt:     return VK_MENU;
    case ModShift:   return VK_SHIFT;
    case ModWin:     return VK_LWIN;
    default:         return 0;
    }
}

// Mouse button -> MOUSEEVENTF_* down/up flag pair.
void mouseFlags(int btn, bool down, DWORD *flag, DWORD *data)
{
    *data = 0;
    switch (btn) {
    case MBtnLeft:
        *flag = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        break;
    case MBtnRight:
        *flag = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        break;
    case MBtnX1:
        *flag = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
        *data = XBUTTON1;
        break;
    case MBtnX2:
        *flag = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
        *data = XBUTTON2;
        break;
    case MBtnMiddle:
    default:
        *flag = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
        break;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

void InputSimulator::sendKey(quint32 vk, bool down)
{
    if (vk == 0)
        return;

    INPUT in{};
    in.type       = INPUT_KEYBOARD;
    in.ki.wVk     = static_cast<WORD>(vk);
    in.ki.wScan   = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = down ? 0u : KEYEVENTF_KEYUP;
    if (isExtendedKey(vk))
        in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;

    submit(&in, 1);
}

void InputSimulator::tapKey(quint32 vk)
{
    if (vk == 0)
        return;

    INPUT in[2] = {};
    for (int i = 0; i < 2; ++i) {
        const bool down = (i == 0);
        in[i].type       = INPUT_KEYBOARD;
        in[i].ki.wVk     = static_cast<WORD>(vk);
        in[i].ki.wScan   = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        in[i].ki.dwFlags = down ? 0u : KEYEVENTF_KEYUP;
        if (isExtendedKey(vk))
            in[i].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    }
    submit(in, 2);
}

void InputSimulator::sendChord(quint32 mods, quint32 vk)
{
    if (vk == 0)
        return;

    // Ctrl, Shift, Alt, Win -- the order every remapper uses, and the order
    // applications expect to see them arrive in.
    static const quint32 kOrder[] = {ModControl, ModShift, ModAlt, ModWin};

    INPUT in[10] = {};
    UINT  n      = 0;
    quint32 pressed[4] = {0, 0, 0, 0};
    int   pressedCount = 0;

    // Hold down the modifiers we were asked for, skipping any the user is
    // already holding so we never release someone else's keypress.
    for (quint32 bit : kOrder) {
        if (!(mods & bit))
            continue;
        const quint32 modVk = modifierVk(bit);
        if (modVk == 0 || isPhysicallyDown(static_cast<int>(modVk)))
            continue;

        in[n].type       = INPUT_KEYBOARD;
        in[n].ki.wVk     = static_cast<WORD>(modVk);
        in[n].ki.wScan   = static_cast<WORD>(MapVirtualKeyW(modVk, MAPVK_VK_TO_VSC));
        in[n].ki.dwFlags = isExtendedKey(modVk) ? KEYEVENTF_EXTENDEDKEY : 0u;
        ++n;
        pressed[pressedCount++] = modVk;
    }

    in[n].type       = INPUT_KEYBOARD;
    in[n].ki.wVk     = static_cast<WORD>(vk);
    in[n].ki.wScan   = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in[n].ki.dwFlags = isExtendedKey(vk) ? KEYEVENTF_EXTENDEDKEY : 0u;
    ++n;

    in[n].type       = INPUT_KEYBOARD;
    in[n].ki.wVk     = static_cast<WORD>(vk);
    in[n].ki.wScan   = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in[n].ki.dwFlags = KEYEVENTF_KEYUP | (isExtendedKey(vk) ? KEYEVENTF_EXTENDEDKEY : 0u);
    ++n;

    // Release in reverse order.
    for (int i = pressedCount - 1; i >= 0; --i) {
        const quint32 modVk = pressed[i];
        in[n].type       = INPUT_KEYBOARD;
        in[n].ki.wVk     = static_cast<WORD>(modVk);
        in[n].ki.wScan   = static_cast<WORD>(MapVirtualKeyW(modVk, MAPVK_VK_TO_VSC));
        in[n].ki.dwFlags = KEYEVENTF_KEYUP | (isExtendedKey(modVk) ? KEYEVENTF_EXTENDEDKEY : 0u);
        ++n;
    }

    submit(in, n);
}

// ---------------------------------------------------------------------------
// Mouse
// ---------------------------------------------------------------------------

void InputSimulator::mouseMoveRelative(int dx, int dy)
{
    if (dx == 0 && dy == 0)
        return;

    INPUT in{};
    in.type       = INPUT_MOUSE;
    in.mi.dx      = dx;
    in.mi.dy      = dy;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    submit(&in, 1);
}

void InputSimulator::mouseButton(int btn, bool down)
{
    DWORD flag = 0;
    DWORD data = 0;
    mouseFlags(btn, down, &flag, &data);

    INPUT in{};
    in.type       = INPUT_MOUSE;
    in.mi.dwFlags = flag;
    in.mi.mouseData = data;
    submit(&in, 1);
}

void InputSimulator::mouseClick(int btn, int count)
{
    if (count < 1)
        count = 1;
    if (count > 20)
        count = 20;

    // One batch for the whole burst: fewer context switches, and the clicks
    // land close enough together for the shell to treat them as a double click.
    INPUT in[40] = {};
    UINT  n      = 0;
    for (int i = 0; i < count; ++i) {
        DWORD down = 0, up = 0, dataDown = 0, dataUp = 0;
        mouseFlags(btn, true, &down, &dataDown);
        mouseFlags(btn, false, &up, &dataUp);

        in[n].type = INPUT_MOUSE;
        in[n].mi.dwFlags = down;
        in[n].mi.mouseData = dataDown;
        ++n;

        in[n].type = INPUT_MOUSE;
        in[n].mi.dwFlags = up;
        in[n].mi.mouseData = dataUp;
        ++n;
    }
    submit(in, n);
}

void InputSimulator::mouseScroll(int amount)
{
    if (amount == 0)
        return;

    INPUT in{};
    in.type         = INPUT_MOUSE;
    in.mi.dwFlags   = MOUSEEVENTF_WHEEL;
    // mouseData is a DWORD, but negative values (scroll down) are expected to
    // arrive as two's complement, so go through LONG first.
    in.mi.mouseData = static_cast<DWORD>(static_cast<LONG>(amount) * WHEEL_DELTA);
    submit(&in, 1);
}

// ---------------------------------------------------------------------------
// Dispatch
// ---------------------------------------------------------------------------

bool InputSimulator::perform(const MappingRule &rule)
{
    switch (rule.action) {
    case ActionKind::KeyChord:
        if (rule.actionVk == 0)
            return false;
        sendChord(rule.actionMods, rule.actionVk);
        return true;

    case ActionKind::MouseClick:
        mouseClick(rule.clickBtn, rule.clickCount);
        return true;

    case ActionKind::MouseMove:
        mouseMoveRelative(rule.moveDx, rule.moveDy);
        return rule.moveDx != 0 || rule.moveDy != 0;

    case ActionKind::MouseScroll:
        mouseScroll(rule.scrollAmount);
        return true;
    }
    return false;
}

quint32 InputSimulator::lastBatchSize()
{
    return g_lastBatchSize.load(std::memory_order_relaxed);
}

bool InputSimulator::lastCallSucceeded()
{
    return g_lastCallSucceeded.load(std::memory_order_relaxed);
}

namespace detail {
void recordBatch(quint32 sent, quint32 requested)
{
    g_lastBatchSize.store(sent, std::memory_order_relaxed);
    g_lastCallSucceeded.store(sent == requested, std::memory_order_relaxed);
}
} // namespace detail

} // namespace pet
