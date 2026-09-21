#include "ForegroundWatcher.h"

#include "Win32Header.h" // after the Qt headers: see the note in that file

namespace pet {

namespace {

// Tolerance when comparing a window rect against a monitor rect.  A window
// maximised by the shell, or one that has been snapped, is routinely a pixel or
// two short of the monitor's own bounds, and treating that as "not fullscreen"
// would leave the pet sitting on top of a film.
constexpr int kFullscreenSlack = 2;

// Windows that cover the monitor but are not "an app the user opened": the
// desktop itself, and the taskbar.  Without this the pet hides itself whenever
// nothing has focus, which is most of the time.
bool isShellWindow(const QString &cls)
{
    static const QStringList kShell = {
        QStringLiteral("progman"), QStringLiteral("workerw"),
        QStringLiteral("shell_traywnd"), QStringLiteral("shell_secondarytraywnd"),
    };
    return kShell.contains(cls.toLower());
}

// Control classes that accept typed text.  A generic "any focused text field
// counts" rule, so a game's chat box or a fullscreen form keeps the pet too --
// which is what "anything you need to type in" means.
bool isTextControl(const QString &cls)
{
    static const QStringList kText = {
        QStringLiteral("edit"),        QStringLiteral("richedit"),
        QStringLiteral("richedit20w"), QStringLiteral("richedit20a"),
        QStringLiteral("richedit50w"), QStringLiteral("scintilla"),
        QStringLiteral("textbox"),     QStringLiteral("tmemo"),
        QStringLiteral("trichtext"),   QStringLiteral("tsynedit"),
        QStringLiteral("memo"),        QStringLiteral("textarea"),
    };
    return kText.contains(cls.toLower());
}

} // namespace

ForegroundState queryForeground()
{
    ForegroundState state;

    const HWND hwnd = GetForegroundWindow();
    if (hwnd == nullptr)
        return state;

    // --- window class and title -------------------------------------------
    wchar_t buf[256] = {};
    if (GetClassNameW(hwnd, buf, 256) > 0)
        state.windowClass = QString::fromWCharArray(buf);
    buf[0] = L'\0';
    if (GetWindowTextW(hwnd, buf, 256) > 0)
        state.windowTitle = QString::fromWCharArray(buf);

    // --- process ------------------------------------------------------------
    DWORD pid = 0;
    const DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    if (pid != 0) {
        // PROCESS_QUERY_LIMITED_INFORMATION works against processes with a
        // higher integrity level than ours, which PROCESS_QUERY_INFORMATION
        // does not -- so this still identifies an elevated editor.
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (proc != nullptr) {
            wchar_t path[MAX_PATH] = {};
            DWORD len = MAX_PATH;
            if (QueryFullProcessImageNameW(proc, 0, path, &len)) {
                const QString full = QString::fromWCharArray(path, int(len));
                const int slash = full.lastIndexOf(QLatin1Char('\\'));
                state.processName = (slash >= 0 ? full.mid(slash + 1) : full).toLower();
            }
            CloseHandle(proc);
        }
    }

    // --- fullscreen ---------------------------------------------------------
    if (!isShellWindow(state.windowClass)) {
        RECT r{};
        if (GetWindowRect(hwnd, &r)) {
            const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(monitor, &mi)) {
                const RECT &m = mi.rcMonitor;
                state.fullscreen =
                    r.left   <= m.left   + kFullscreenSlack &&
                    r.top    <= m.top    + kFullscreenSlack &&
                    r.right  >= m.right  - kFullscreenSlack &&
                    r.bottom >= m.bottom - kFullscreenSlack;
            }
        }
    }

    // --- is anything actually accepting text? -------------------------------
    GUITHREADINFO gi{};
    gi.cbSize = sizeof(gi);
    if (tid != 0 && GetGUIThreadInfo(tid, &gi) && gi.hwndFocus != nullptr) {
        buf[0] = L'\0';
        if (GetClassNameW(gi.hwndFocus, buf, 256) > 0)
            state.typing = isTextControl(QString::fromWCharArray(buf));
    }

    return state;
}

bool shouldYieldToForeground(const ForegroundState &state, const QStringList &typingApps)
{
    if (!state.fullscreen)
        return false;

    // A focused text field means the user is typing into whatever this is,
    // list or no list.
    if (state.typing)
        return false;

    // Case-insensitive: the caller lower-cases what it reads, but relying on
    // that made the function quietly wrong for any other caller.
    if (!state.processName.isEmpty()
        && typingApps.contains(state.processName, Qt::CaseInsensitive)) {
        return false;
    }

    return true;
}

QStringList defaultTypingApps()
{
    return {
        // Editors and IDEs
        QStringLiteral("code.exe"), QStringLiteral("code - insiders.exe"),
        QStringLiteral("vscodium.exe"), QStringLiteral("cursor.exe"),
        QStringLiteral("windsurf.exe"), QStringLiteral("trae.exe"),
        QStringLiteral("zed.exe"), QStringLiteral("sublime_text.exe"),
        QStringLiteral("notepad++.exe"), QStringLiteral("notepad.exe"),
        QStringLiteral("notepad3.exe"), QStringLiteral("atom.exe"),
        QStringLiteral("brackets.exe"), QStringLiteral("kate.exe"),
        QStringLiteral("geany.exe"), QStringLiteral("helix.exe"),
        QStringLiteral("devenv.exe"), QStringLiteral("msdev.exe"),
        QStringLiteral("idea64.exe"), QStringLiteral("pycharm64.exe"),
        QStringLiteral("clion64.exe"), QStringLiteral("goland64.exe"),
        QStringLiteral("webstorm64.exe"), QStringLiteral("phpstorm64.exe"),
        QStringLiteral("rubymine64.exe"), QStringLiteral("rider64.exe"),
        QStringLiteral("datagrip64.exe"), QStringLiteral("rustrover64.exe"),
        QStringLiteral("studio64.exe"), QStringLiteral("eclipse.exe"),
        QStringLiteral("netbeans64.exe"), QStringLiteral("uv4.exe"),
        QStringLiteral("iaride.exe"),

        // Terminals
        QStringLiteral("windowsterminal.exe"), QStringLiteral("wt.exe"),
        QStringLiteral("cmd.exe"), QStringLiteral("conhost.exe"),
        QStringLiteral("powershell.exe"), QStringLiteral("pwsh.exe"),
        QStringLiteral("mintty.exe"), QStringLiteral("putty.exe"),
        QStringLiteral("kitty.exe"), QStringLiteral("alacritty.exe"),
        QStringLiteral("wezterm-gui.exe"), QStringLiteral("tabby.exe"),
        QStringLiteral("conemu64.exe"), QStringLiteral("cmder.exe"),
        QStringLiteral("bash.exe"), QStringLiteral("wsl.exe"),

        // vim family
        QStringLiteral("vim.exe"), QStringLiteral("gvim.exe"),
        QStringLiteral("nvim.exe"), QStringLiteral("nvim-qt.exe"),
        QStringLiteral("emacs.exe"),

        // Writing
        QStringLiteral("winword.exe"), QStringLiteral("onenote.exe"),
        QStringLiteral("typora.exe"), QStringLiteral("obsidian.exe"),
        QStringLiteral("notion.exe"), QStringLiteral("logseq.exe"),
        QStringLiteral("marktext.exe"), QStringLiteral("wps.exe"),
    };
}

} // namespace pet
