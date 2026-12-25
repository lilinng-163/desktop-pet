// ---------------------------------------------------------------------------
// Desktop pet with global keyboard / mouse remapping.
//
//   DesktopPet.exe              start the pet
//   DesktopPet.exe --selftest   run the diagnostic checks and exit
//
// The --selftest path exists because the GUI build has no console: it writes a
// report next to the config file and to stdout, which is the only practical way
// to verify the Win32 plumbing on a machine you cannot interact with.
// ---------------------------------------------------------------------------

#include "InputSimulator.h"
#include "AutoStart.h"
#include "ForegroundWatcher.h"
#include "MappingDialog.h"
#include "MappingEngine.h"
#include "MappingRule.h"
#include "PetRenderer.h"
#include "PetWindow.h"

#include <QApplication>
#include <QBuffer>
#include <QDataStream>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QHash>
#include <QPainter>
#include <QPixmap>
#include <QStandardPaths>
#include <QTextStream>

#include <cstdio>

using namespace pet;

namespace {

void installApplicationStyle(QApplication &app)
{
    QFont uiFont;
    uiFont.setFamilies({QStringLiteral("Segoe UI Variable Text"),
                        QStringLiteral("Microsoft YaHei UI"),
                        QStringLiteral("Segoe UI")});
    uiFont.setPointSize(10);
    app.setFont(uiFont);

    // Keep the transparent pet canvas untouched.  The style is deliberately
    // scoped to menus, dialogs and their controls so the utility surfaces feel
    // like one calm, modern desktop control panel derived from the cat's palette.
    app.setStyleSheet(QStringLiteral(R"QSS(
        QDialog, QMessageBox {
            background: #F2F6FB;
            color: #1E3145;
        }
        QDialog QLabel {
            color: #30475E;
        }
        QFrame#dialogHeader {
            background: #FFFFFF;
            border: 1px solid #DAE3EF;
            border-radius: 12px;
        }
        QLabel#dialogTitle {
            color: #1E3145;
            font-size: 16px;
            font-weight: 700;
        }
        QLabel#dialogSubtitle {
            color: #5A718A;
            font-size: 12px;
        }
        QLabel#statusBadge {
            color: #2E64A1;
            background: #E8F1FC;
            border: 1px solid #C8DCF5;
            border-radius: 11px;
            padding: 4px 12px;
            font-size: 12px;
            font-weight: 600;
        }
        QFrame#rulePreviewCard {
            background: #FFFFFF;
            border: 1px solid #D6E2F0;
            border-radius: 11px;
        }
        QLabel#previewTag {
            color: #607891;
            font-size: 12px;
            font-weight: 600;
        }
        QLabel#previewPill {
            color: #2A578D;
            background: #EAF2FC;
            border: 1px solid #C7DBF4;
            border-radius: 7px;
            padding: 4px 10px;
            font-weight: 600;
        }
        QLabel#previewPillAction {
            color: #9A482B;
            background: #FFF1EB;
            border: 1px solid #F6CFC0;
            border-radius: 7px;
            padding: 4px 10px;
            font-weight: 600;
        }
        QLabel#previewArrow {
            color: #7A91A9;
            font-size: 15px;
            font-weight: 700;
        }
        QLabel#mutedHint, QLabel#footerHint {
            color: #657C94;
            font-size: 12px;
        }
        QFrame#dividerLine {
            background: #DCE5F0;
            border: none;
        }
        QGroupBox {
            background: #FFFFFF;
            border: 1px solid #DAE3EF;
            border-radius: 11px;
            margin-top: 14px;
            padding: 16px 14px 12px 14px;
            font-weight: 600;
            color: #253C54;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            subcontrol-position: top left;
            left: 12px;
            padding: 1px 8px;
            border-radius: 6px;
            background: #F2F6FB;
            color: #365270;
        }
        QLineEdit, QComboBox, QSpinBox {
            min-height: 24px;
            padding: 5px 10px;
            color: #1E3145;
            background: #FFFFFF;
            border: 1px solid #C2D0E0;
            border-radius: 8px;
            selection-background-color: #78A8E6;
            selection-color: #FFFFFF;
        }
        QLineEdit:hover, QComboBox:hover, QSpinBox:hover {
            border-color: #78A8E6;
            background: #FCFDFE;
        }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus {
            border: 2px solid #4C79B5;
            padding: 4px 9px;
        }
        QComboBox::drop-down {
            width: 26px;
            border: none;
            border-top-right-radius: 8px;
            border-bottom-right-radius: 8px;
        }
        QComboBox QAbstractItemView {
            background: #FFFFFF;
            border: 1px solid #C8D6E6;
            border-radius: 8px;
            padding: 4px;
            selection-background-color: #E6F0FC;
            selection-color: #1E3145;
            outline: none;
        }
        QPushButton {
            min-height: 26px;
            padding: 5px 14px;
            color: #26425E;
            background: #E8F0FA;
            border: 1px solid #C8D8EA;
            border-radius: 8px;
            font-weight: 500;
        }
        QPushButton:hover {
            background: #DCE9F9;
            border-color: #7FA9E0;
        }
        QPushButton:pressed {
            background: #CCDEF4;
        }
        QPushButton:focus {
            border: 2px solid #4C79B5;
            padding: 4px 13px;
        }
        QPushButton:disabled {
            color: #9AA9B9;
            background: #EFF3F8;
            border-color: #DFE6EF;
        }
        QPushButton#addRuleButton {
            color: #26548C;
            background: #E3EFFC;
            border: 1px solid #B7D1F0;
            font-weight: 600;
        }
        QPushButton#addRuleButton:hover {
            background: #D4E6FA;
            border-color: #78A8E6;
        }
        QPushButton#subtleButton {
            color: #46607A;
            background: #FFFFFF;
            border: 1px solid #D3DEEB;
        }
        QPushButton#subtleButton:hover {
            background: #F4F8FD;
            border-color: #9BBCE6;
        }
        QPushButton#primaryButton {
            color: #FFFFFF;
            background: #4C79B5;
            border-color: #4C79B5;
            font-weight: 600;
        }
        QPushButton#primaryButton:hover {
            background: #3E6BA6;
            border-color: #3E6BA6;
        }
        QPushButton#captureButton {
            background: #F8FBFF;
            border: 1.5px dashed #78A8E6;
            color: #346099;
            font-weight: 600;
            padding: 6px 14px;
        }
        QPushButton#captureButton:hover {
            background: #EEF5FE;
            border-color: #4C79B5;
        }
        QPushButton#captureButton[capturing="true"] {
            background: #FFF2EC;
            border: 1.5px solid #FF8E64;
            color: #B44D29;
        }
        QPushButton#dangerButton {
            color: #B04A35;
            background: #FFF4F0;
            border-color: #F2C9BC;
        }
        QPushButton#dangerButton:hover {
            background: #FFE8E0;
            border-color: #E79F88;
        }
        QPushButton#dangerButton:disabled {
            color: #B6A6A2;
            background: #F7F3F2;
            border-color: #E7DFDD;
        }
        QCheckBox {
            spacing: 8px;
            color: #2D445C;
        }
        QCheckBox::indicator {
            width: 16px;
            height: 16px;
            border-radius: 5px;
            border: 1.5px solid #B5C5D8;
            background: #FFFFFF;
        }
        QCheckBox::indicator:hover {
            border-color: #6B9CE0;
        }
        QCheckBox::indicator:checked {
            background: #4C79B5;
            border-color: #4C79B5;
        }
        QCheckBox#warningCheck {
            padding: 10px 12px;
            color: #92462F;
            background: #FFF5F0;
            border: 1px solid #F2CFC2;
            border-radius: 9px;
            font-weight: 500;
        }
        QCheckBox#warningCheck::indicator:checked {
            background: #E8744B;
            border-color: #E8744B;
        }
        QTableWidget {
            color: #263D55;
            background: #FFFFFF;
            alternate-background-color: #F8FAFD;
            border: 1px solid #DAE3EF;
            border-radius: 11px;
            gridline-color: transparent;
            selection-color: #1E3145;
            selection-background-color: #E3EFFC;
            outline: none;
        }
        QHeaderView::section {
            padding: 10px 10px;
            color: #546C85;
            background: #EDF3FA;
            border: none;
            border-bottom: 1px solid #D5E0EC;
            font-size: 12px;
            font-weight: 600;
        }
        QTableWidget::item {
            padding: 8px 10px;
            border: none;
            border-bottom: 1px solid #EFF3F8;
        }
        QTableWidget::item:selected {
            background: #E3EFFC;
            color: #1E3145;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 4px 2px;
        }
        QScrollBar::handle:vertical {
            background: #C7D4E3;
            border-radius: 4px;
            min-height: 28px;
        }
        QScrollBar::handle:vertical:hover {
            background: #9CB4CF;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
        QMenu {
            padding: 7px;
            color: #1E3145;
            background: #FFFFFF;
            border: 1px solid #CBD7E6;
            border-radius: 10px;
        }
        QMenu::item {
            padding: 7px 32px 7px 14px;
            border-radius: 6px;
        }
        QMenu::item:selected {
            background: #E6F0FC;
            color: #1A3656;
        }
        QMenu::item:disabled {
            color: #9AA8B6;
        }
        QMenu::separator {
            height: 1px;
            margin: 6px 10px;
            background: #E5ECF4;
        }
        QToolTip {
            color: #FFFFFF;
            background: #1E3145;
            border: 1px solid #2C445E;
            border-radius: 6px;
            padding: 6px 8px;
        }
    )QSS"));
}

QString configDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir;
}

QString logFilePath()
{
    return configDir() + QStringLiteral("/selftest.log");
}

QString runtimeLogPath()
{
    return configDir() + QStringLiteral("/runtime.log");
}

// The GUI build has no console, so anything qInfo/qWarning prints would vanish.
// Routing it to a file is the only way to see what a running pet is doing.
void messageHandler(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    static QFile file(runtimeLogPath());
    static const bool opened =
        file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);

    const char *level = "info";
    switch (type) {
    case QtDebugMsg:    level = "debug"; break;
    case QtInfoMsg:     level = "info";  break;
    case QtWarningMsg:  level = "warn";  break;
    case QtCriticalMsg: level = "crit";  break;
    case QtFatalMsg:    level = "fatal"; break;
    }

    if (opened) {
        QTextStream out(&file);
        out << QDateTime::currentDateTime().toString(Qt::ISODate) << " [" << level << "] "
            << message << Qt::endl;
        out.flush();
    }

    if (type == QtFatalMsg)
        abort();
}

// Named writeLine rather than emit(): Qt defines `emit` as a macro, so a
// function of that name would silently expand to nothing.
void writeLine(const QString &line)
{
    QTextStream out(stdout);
    out << line << Qt::endl;
}

// Exercises the bits that only fail at runtime: rule serialisation round-trip,
// SendInput acceptance, and the key-name tables the UI depends on.
int runSelfTest()
{
    QStringList report;
    bool yieldingOk = true;
    bool autostartPass = true;
    report << QStringLiteral("=== DesktopPet selftest ===");

    // --- 1. key name tables -------------------------------------------------
    int namedOk = 0;
    for (const NamedKey &key : namedKeys()) {
        if (key.vk != 0 && key.name != nullptr)
            ++namedOk;
    }
    report << QStringLiteral("named keys: %1 entries").arg(namedOk);
    report << QStringLiteral("vkName(0x14)  = %1").arg(vkName(0x14));
    report << QStringLiteral("vkName(0x41)  = %1").arg(vkName(0x41));
    report << QStringLiteral("vkName(0x7B)  = %1").arg(vkName(0x7B));

    bool roundTripOk = true;
    for (quint32 vk : {0x14u, 0x1Bu, 0x43u, 0x70u, 0x25u}) {
        const QString name = vkName(vk);
        bool ok = false;
        const quint32 back = vkFromName(name, &ok);
        if (!ok || back != vk) {
            roundTripOk = false;
            report << QStringLiteral("  name round-trip FAILED for 0x%1 (%2 -> 0x%3)")
                          .arg(vk, 0, 16).arg(name).arg(back, 0, 16);
        }
    }
    report << QStringLiteral("key name round-trip: %1")
                  .arg(roundTripOk ? QStringLiteral("OK") : QStringLiteral("FAILED"));

    // --- 2. rule JSON round-trip -------------------------------------------
    const QList<MappingRule> defaults = defaultRules();
    report << QStringLiteral("default rules: %1").arg(defaults.size());
    bool jsonOk = true;
    for (const MappingRule &rule : defaults) {
        const MappingRule back = MappingRule::fromJson(rule.toJson());
        if (back.name != rule.name || back.trigger != rule.trigger
            || back.triggerVk != rule.triggerVk || back.action != rule.action
            || back.actionVk != rule.actionVk || back.actionMods != rule.actionMods
            || back.triggerBtn != rule.triggerBtn || back.clickCount != rule.clickCount
            || back.mods != rule.mods || back.swallow != rule.swallow) {
            jsonOk = false;
            report << QStringLiteral("  JSON round-trip FAILED for '%1'").arg(rule.name);
        }
        report << QStringLiteral("  %1  [%2]  ->  %3")
                      .arg(rule.enabled ? QStringLiteral("on ") : QStringLiteral("off"),
                           describeTrigger(rule), describeAction(rule));
    }
    report << QStringLiteral("rule JSON round-trip: %1")
                  .arg(jsonOk ? QStringLiteral("OK") : QStringLiteral("FAILED"));

    // --- 3. rule matching ---------------------------------------------------
    // The heart of the program.  Dry run resolves rules without synthesising
    // anything, so this is safe to execute unattended.
    MappingEngine engine;
    engine.setDryRun(true);
    engine.setRules(defaultRules());

    struct Check {
        const char *what;
        bool        got;
        bool        want;
    };
    QList<Check> checks;
    auto record = [&checks](const char *what, bool got, bool want) {
        checks.append({what, got, want});
    };

    // CapsLock is the first default rule and swallows.
    HookOutcome out = engine.onKey(0x14, ModNone, true);
    record("CapsLock down fires", out.fired, true);
    record("CapsLock down swallows", out.swallow, true);
    record("CapsLock rule is the Esc remap",
           out.fired && out.rule.actionVk == 0x1B, true);

    // Its matching release must be swallowed too, or a stray key-up escapes.
    out = engine.onKey(0x14, ModNone, false);
    record("CapsLock up also swallowed", out.swallow, true);

    // Exact modifier matching: a plain rule must not fire while Ctrl is held.
    out = engine.onKey(0x14, ModControl, true);
    record("CapsLock + Ctrl does NOT fire", out.fired, false);

    // An unmapped key passes through untouched.
    out = engine.onKey(0x41, ModNone, true);
    record("unmapped 'A' passes through", out.fired, false);
    record("unmapped 'A' not swallowed", out.swallow, false);

    // Mouse side button -> Ctrl+C.
    out = engine.onMouseButton(MBtnX1, ModNone, true);
    record("mouse X1 fires", out.fired, true);
    record("mouse X1 maps to Ctrl+C",
           out.fired && out.rule.actionMods == ModControl && out.rule.actionVk == 0x43, true);
    out = engine.onMouseButton(MBtnX1, ModNone, false);
    record("mouse X1 release swallowed", out.swallow, true);

    // Middle button -> double left click.
    out = engine.onMouseButton(MBtnMiddle, ModNone, true);
    record("middle button double-clicks",
           out.fired && out.rule.clickBtn == MBtnLeft && out.rule.clickCount == 2, true);

    // The Ctrl+wheel rule ships disabled, so it must not fire.
    out = engine.onWheel(1, ModControl);
    record("disabled wheel rule does not fire", out.fired, false);

    // Enable it and it should, but only in the configured direction.
    QList<MappingRule> tweaked = defaultRules();
    for (MappingRule &rule : tweaked)
        rule.enabled = true;
    engine.setRules(tweaked);
    out = engine.onWheel(1, ModControl);
    record("enabled Ctrl+wheel fires", out.fired, true);
    out = engine.onWheel(-1, ModControl);
    record("Ctrl+wheel down does not fire", out.fired, false);
    out = engine.onWheel(1, ModNone);
    record("plain wheel does not fire", out.fired, false);

    // Suspension must silence everything (the rule editor relies on this).
    engine.setSuspended(true);
    out = engine.onKey(0x14, ModNone, true);
    record("suspended engine stays silent", out.fired, false);
    engine.setSuspended(false);

    // Turning mapping off does the same.
    engine.setEnabled(false);
    out = engine.onKey(0x14, ModNone, true);
    record("disabled engine stays silent", out.fired, false);
    engine.setEnabled(true);

    int passed = 0;
    for (const Check &check : checks) {
        const bool ok = (check.got == check.want);
        if (ok)
            ++passed;
        report << QStringLiteral("  %1 %2").arg(ok ? QStringLiteral("[ok]  ")
                                                   : QStringLiteral("[FAIL]"),
                                               QString::fromLatin1(check.what));
    }
    const bool matchingOk = (passed == checks.size());
    report << QStringLiteral("rule matching: %1/%2 checks passed")
                  .arg(passed).arg(checks.size());

    // --- 3b. fullscreen yielding -------------------------------------------
    // The decision half is checked here; the detection half (reading the real
    // foreground window) cannot be unit-tested and was verified against a live
    // fullscreen app instead.
    {
        const QStringList typing = defaultTypingApps();
        auto st = [](const char *proc, bool fullscreen, bool typingFocus) {
            ForegroundState f;
            f.processName = QString::fromLatin1(proc);
            f.fullscreen = fullscreen;
            f.typing = typingFocus;
            return f;
        };
        struct YieldCase { const char *what; ForegroundState state; bool want; };
        const QList<YieldCase> yieldCases = {
            {"fullscreen game hides the pet",
             st("game.exe", true, false), true},
            {"fullscreen video hides the pet",
             st("potplayer.exe", true, false), true},
            {"fullscreen editor stays",
             st("code.exe", true, false), false},
            {"fullscreen terminal stays",
             st("windowsterminal.exe", true, false), false},
            {"fullscreen vim stays",
             st("nvim-qt.exe", true, false), false},
            {"fullscreen window with a focused text box stays",
             st("unknownapp.exe", true, true), false},
            {"windowed editor stays",
             st("code.exe", false, false), false},
            {"windowed game stays",
             st("game.exe", false, false), false},
            {"fullscreen hit-test is case-insensitive on the process name",
             st("CODE.EXE", true, false), false},
        };

        int yieldPassed = 0;
        for (const YieldCase &c : yieldCases) {
            const bool got = shouldYieldToForeground(c.state, typing);
            const bool ok = (got == c.want);
            if (ok)
                ++yieldPassed;
            report << QStringLiteral("  %1 %2").arg(ok ? QStringLiteral("[ok]  ")
                                                        : QStringLiteral("[FAIL]"),
                                                    QString::fromLatin1(c.what));
        }
        report << QStringLiteral("typing-app list: %1 entries").arg(typing.size());
        report << QStringLiteral("fullscreen yielding: %1/%2 checks passed")
                      .arg(yieldPassed).arg(yieldCases.size());
        yieldingOk = (yieldPassed == yieldCases.size());
    }

    // --- 4. SendInput acceptance -------------------------------------------
    // A zero-length move is a real, side-effect-free SendInput call: it tells
    // us whether this process is allowed to synthesise input at all, which is
    // the one thing that silently fails when a policy or an integrity level
    // gets in the way.
    InputSimulator::mouseMoveRelative(0, 1);
    const bool moved = InputSimulator::lastCallSucceeded();
    InputSimulator::mouseMoveRelative(0, -1);
    const bool movedBack = InputSimulator::lastCallSucceeded();
    report << QStringLiteral("SendInput(MOUSEEVENTF_MOVE): %1 / %2")
                  .arg(moved ? QStringLiteral("accepted") : QStringLiteral("REJECTED"),
                       movedBack ? QStringLiteral("accepted") : QStringLiteral("REJECTED"));

    // --- 5. renderer --------------------------------------------------------
    const QIcon icon = PetRenderer::makeIcon(32);
    report << QStringLiteral("tray icon rendered: %1 (%2x%3)")
                  .arg(icon.isNull() ? QStringLiteral("NULL") : QStringLiteral("ok"))
                  .arg(icon.availableSizes().isEmpty() ? 0
                                                       : icon.availableSizes().first().width())
                  .arg(icon.availableSizes().isEmpty() ? 0
                                                       : icon.availableSizes().first().height());
    const bool keyboardLayoutsOk =
        PetRenderer::hasKey(KeyboardStyle::Wasd, 0x57)
        && !PetRenderer::hasKey(KeyboardStyle::Wasd, 0x50)
        && PetRenderer::hasKey(KeyboardStyle::Left, 0x50)
        && !PetRenderer::hasKey(KeyboardStyle::Left, 0x25)
        && PetRenderer::hasKey(KeyboardStyle::Full, 0x25);
    report << QStringLiteral("keyboard styles: %1")
                  .arg(keyboardLayoutsOk ? QStringLiteral("OK")
                                         : QStringLiteral("FAILED"));

    // --- 6. auto-start registry round-trip ---------------------------------
    // The only way to exercise this without someone clicking the menu.
    //
    // It writes HKCU\...\Run\DesktopPet and then puts back what it found.  If
    // an entry already exists that points somewhere else, the test is skipped
    // rather than clobbering it -- that entry belongs to another copy.
    {
        const QString before = autoStartCommand();
        const bool wasOn = isAutoStartEnabled();
        const QString mine = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());

        QString saved = before;
        saved.remove(QLatin1Char('"'));

        bool autostartOk = true;
        if (wasOn || before.isEmpty() || saved.compare(mine, Qt::CaseInsensitive) == 0) {
            const bool onOk = setAutoStartEnabled(true) && isAutoStartEnabled();
            const QString written = autoStartCommand();
            const bool offOk = setAutoStartEnabled(false) && !isAutoStartEnabled();

            // Put it back the way it was.
            if (wasOn)
                setAutoStartEnabled(true);
            const bool restored = (isAutoStartEnabled() == wasOn);

            report << QStringLiteral("  %1 enable writes the entry")
                          .arg(onOk ? QStringLiteral("[ok]  ") : QStringLiteral("[FAIL]"));
            report << QStringLiteral("  %1 entry is the quoted exe path (%2)")
                          .arg(written.contains(mine, Qt::CaseInsensitive)
                                   ? QStringLiteral("[ok]  ") : QStringLiteral("[FAIL]"),
                               written);
            report << QStringLiteral("  %1 disable removes it")
                          .arg(offOk ? QStringLiteral("[ok]  ") : QStringLiteral("[FAIL]"));
            report << QStringLiteral("  %1 original state restored")
                          .arg(restored ? QStringLiteral("[ok]  ") : QStringLiteral("[FAIL]"));
            autostartOk = onOk && offOk && restored && written.contains(mine, Qt::CaseInsensitive);
        } else {
            report << QStringLiteral("  [--]  skipped: an entry for another copy exists (%1)")
                          .arg(before);
        }
        report << QStringLiteral("auto-start round-trip: %1")
                      .arg(autostartOk ? QStringLiteral("OK") : QStringLiteral("FAILED"));
        autostartPass = autostartOk;
    }

    // --- 7. paths -----------------------------------------------------------
    report << QStringLiteral("config dir: %1")
                  .arg(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));

    report << QStringLiteral("=== selftest done ===");

    QFile file(logFilePath());
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream out(&file);
        for (const QString &line : report)
            out << line << Qt::endl;
        out.flush();
        file.close();
    }

    for (const QString &line : report)
        writeLine(line);

    const bool pass = roundTripOk && jsonOk && matchingOk && yieldingOk && autostartPass
                       && moved && movedBack && !icon.isNull() && keyboardLayoutsOk;
    writeLine(QStringLiteral("RESULT: %1").arg(pass ? QStringLiteral("PASS") : QStringLiteral("FAIL")));
    return pass ? 0 : 1;
}

} // namespace

// Renders the scene once, offscreen, to a PNG.  This is how the drawing gets
// checked on a machine nobody can sit in front of -- and how the pressed-key
// and paw states can be inspected at all, since the live hook deliberately
// ignores the synthesised events a test would have to use to drive it.
static int renderToFile(const QString &path, const QString &keys, const QString &buttons,
                        const QString &bg, const QString &mouseNx,
                        const QString &keyboardName, const QString &themeName)
{
    const int factor = 3;
    const QSize canvas = PetRenderer::canvasUnits();
    QPixmap pixmap(canvas * factor);
    // Default to transparent, the way the real window is; --bg paints an opaque
    // colour instead, which is how the scene gets checked against a light
    // desktop.
    pixmap.fill(bg.isEmpty() ? QColor(Qt::transparent) : QColor(bg));

    PetFrame frame;
    const QString keyboard = keyboardName.trimmed().toLower();
    if (keyboard.isEmpty() || keyboard == QStringLiteral("full"))
        frame.keyboardStyle = KeyboardStyle::Full;
    else if (keyboard == QStringLiteral("left"))
        frame.keyboardStyle = KeyboardStyle::Left;
    else if (keyboard == QStringLiteral("wasd"))
        frame.keyboardStyle = KeyboardStyle::Wasd;
    else {
        writeLine(QStringLiteral("render: unknown keyboard style '%1' (use wasd, left or full)")
                      .arg(keyboardName));
        return 2;
    }

    const QString theme = themeName.trimmed().toLower();
    if (theme.isEmpty() || theme == QStringLiteral("blue"))
        frame.theme = CatTheme::Blue;
    else if (theme == QStringLiteral("ginger"))
        frame.theme = CatTheme::Ginger;
    else if (theme == QStringLiteral("tuxedo"))
        frame.theme = CatTheme::Tuxedo;
    else if (theme == QStringLiteral("cream"))
        frame.theme = CatTheme::Cream;
    else {
        writeLine(QStringLiteral("render: unknown theme '%1' (use blue, ginger, tuxedo or cream)")
                      .arg(themeName));
        return 2;
    }
    frame.body = PetRenderer::themeBodyColor(frame.theme);

    frame.time = 0.4;
    frame.mood = Mood::Idle;
    frame.leftPaw = PetRenderer::leftPawRestPosition(frame.keyboardStyle);
    frame.mousePos = PetRenderer::mouseRestPosition();
    frame.blink = 0.0;

    // Keys arrive as a comma-separated list of names, e.g. "A,S,Space".
    if (!keys.isEmpty()) {
        const QStringList names = keys.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &raw : names) {
            bool ok = false;
            const quint32 vk = vkFromName(raw.trimmed(), &ok);
            if (!ok || !PetRenderer::hasKey(frame.keyboardStyle, vk)) {
                writeLine(QStringLiteral("render: unknown key name '%1'").arg(raw.trimmed()));
                return 2;
            }
            frame.pressedKeys.insert(vk);
            frame.leftPaw = PetRenderer::keyCentre(frame.keyboardStyle, vk); // reach for the last one
        }
        frame.leftPawPress = 1.0;
    }

    const QStringList btnNames = buttons.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &raw : btnNames) {
        static const QHash<QString, int> map = {
            {QStringLiteral("left"), MBtnLeft},   {QStringLiteral("right"), MBtnRight},
            {QStringLiteral("middle"), MBtnMiddle}, {QStringLiteral("x1"), MBtnX1},
            {QStringLiteral("x2"), MBtnX2},
        };
        const auto it = map.constFind(raw.trimmed().toLower());
        if (it == map.constEnd()) {
            writeLine(QStringLiteral("render: unknown button '%1'").arg(raw.trimmed()));
            return 2;
        }
        frame.mouseButtons[it.value()] = true;
        frame.rightPawPress = 1.0;
    }

    // --mouse nx,ny pins the pointer to a normalised spot on its travel range,
    // which is how the pad mapping gets checked without a live cursor.
    if (!mouseNx.isEmpty()) {
        const QStringList parts = mouseNx.split(QLatin1Char(','));
        if (parts.size() == 2) {
            const qreal nx = qBound(0.0, parts.at(0).toDouble(), 1.0);
            const qreal ny = qBound(0.0, parts.at(1).toDouble(), 1.0);
            const QRectF travel = PetRenderer::mouseTravelRect();
            frame.mousePos = QPointF(travel.left() + (1.0 - nx) * travel.width(),
                                     travel.top() + (1.0 - ny) * travel.height());
            frame.gaze = QPointF((0.5 - nx) * 2.0, (ny - 0.5) * 2.0 * 0.85);
        }
    } else if (!btnNames.isEmpty()) {
        // Otherwise a still render with a button held still shows the mouse off
        // centre, rather than sitting dead centre on the pad.
        const QRectF travel = PetRenderer::mouseTravelRect();
        frame.mousePos = QPointF(travel.left() + travel.width() * 0.34,
                                 travel.top() + travel.height() * 0.30);
    }

    {
        QPainter p(&pixmap);
        PetRenderer::render(p, pixmap.size(), frame);
    }

    if (!pixmap.save(path)) {
        writeLine(QStringLiteral("render: could not write %1").arg(path));
        return 1;
    }
    writeLine(QStringLiteral("render: wrote %1 (%2x%3)")
                  .arg(path).arg(pixmap.width()).arg(pixmap.height()));
    return 0;
}

static int renderSettingsPreview(const QString &path)
{
    MappingEngine engine;
    engine.setRules(defaultRules());

    MappingDialog dialog(&engine);
    dialog.resize(dialog.sizeHint().expandedTo(QSize(800, 560)));
    dialog.show();
    QApplication::processEvents();
    const QPixmap pixmap = dialog.grab();
    dialog.hide();

    if (!pixmap.save(path)) {
        writeLine(QStringLiteral("render-settings: could not write %1").arg(path));
        return 1;
    }
    writeLine(QStringLiteral("render-settings: wrote %1 (%2x%3)")
                  .arg(path).arg(pixmap.width()).arg(pixmap.height()));
    return 0;
}

// Writes a multi-resolution .ico of the cat.
//
// Windows wants BMP frames for the small sizes and a PNG frame at 256, so both
// are produced: a PNG-only icon is accepted but Explorer falls back to a
// blurry generic glyph in the taskbar and the small list views.
static bool writeIco(const QString &path)
{
    const QList<int> sizes = {16, 24, 32, 48, 64, 128, 256};

    QList<QByteArray> frames;
    for (int s : sizes) {
        const QImage img = PetRenderer::makeIcon(s).pixmap(s, s)
                               .toImage().convertToFormat(QImage::Format_ARGB32);
        if (img.isNull()) {
            writeLine(QStringLiteral("icon: could not render %1 px").arg(s));
            return false;
        }

        if (s >= 256) {
            QByteArray png;
            QBuffer buf(&png);
            buf.open(QIODevice::WriteOnly);
            img.save(&buf, "PNG");
            frames.append(png);
            continue;
        }

        // BMP frame: 40-byte header, BGRA pixels bottom-up, then a 1bpp AND
        // mask -- which every renderer still expects even though 32bpp pixels
        // carry their own alpha.
        const int w = s;
        const int h = s;
        const int maskStride = ((w + 31) / 32) * 4;

        QByteArray frame;
        {
            QDataStream out(&frame, QIODevice::WriteOnly);
            out.setByteOrder(QDataStream::LittleEndian);
            out << quint32(40) << qint32(w) << qint32(h * 2)
                << quint16(1) << quint16(32) << quint32(0)
                << quint32(w * h * 4 + maskStride * h)
                << qint32(0) << qint32(0) << quint32(0) << quint32(0);
        }
        for (int y = h - 1; y >= 0; --y) {
            const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb c = row[x];
                frame.append(char(qBlue(c)));
                frame.append(char(qGreen(c)));
                frame.append(char(qRed(c)));
                frame.append(char(qAlpha(c)));
            }
        }
        frame.append(QByteArray(maskStride * h, char(0)));
        frames.append(frame);
    }

    QByteArray dir;
    {
        QDataStream out(&dir, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out << quint16(0) << quint16(1) << quint16(frames.size());

        quint32 offset = quint32(6 + 16 * frames.size());
        for (int i = 0; i < sizes.size(); ++i) {
            const int s = sizes.at(i);
            out << quint8(s >= 256 ? 0 : s)  // 0 means 256 in the ICO header
                << quint8(s >= 256 ? 0 : s)
                << quint8(0) << quint8(0)
                << quint16(1) << quint16(32)
                << quint32(frames.at(i).size())
                << quint32(offset);
            offset += quint32(frames.at(i).size());
        }
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        writeLine(QStringLiteral("icon: could not write %1").arg(path));
        return false;
    }
    file.write(dir);
    for (const QByteArray &f : frames)
        file.write(f);
    file.close();

    writeLine(QStringLiteral("icon: wrote %1 (%2 frames, %3 bytes)")
                  .arg(path).arg(frames.size()).arg(QFileInfo(path).size()));
    return true;
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("DesktopPet"));
    QApplication::setOrganizationName(QStringLiteral("DesktopPet"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    // A desktop pet lives in the tray: closing the window must not end the
    // process, and the last window closing is the normal state while hidden.
    QApplication::setQuitOnLastWindowClosed(false);

    const QStringList arguments = app.arguments();

    if (arguments.contains(QStringLiteral("--selftest")))
        return runSelfTest();

    if (arguments.contains(QStringLiteral("--icon"))) {
        const int at = arguments.indexOf(QStringLiteral("--icon"));
        const bool hasPath = (at + 1 < arguments.size())
                             && !arguments.at(at + 1).startsWith(QLatin1Char('-'));
        return writeIco(hasPath ? arguments.at(at + 1)
                                : QStringLiteral("desktop-pet.ico")) ? 0 : 1;
    }

    if (arguments.contains(QStringLiteral("--render"))) {
        const int at = arguments.indexOf(QStringLiteral("--render"));
        const bool hasPath = (at + 1 < arguments.size())
                             && !arguments.at(at + 1).startsWith(QLatin1Char('-'));
        const QString path = hasPath ? arguments.at(at + 1) : QStringLiteral("scene.png");

        const int keyAt = arguments.indexOf(QStringLiteral("--keys"));
        const int btnAt = arguments.indexOf(QStringLiteral("--buttons"));
        const QString keys = (keyAt >= 0 && keyAt + 1 < arguments.size())
                                 ? arguments.at(keyAt + 1) : QString();
        const QString buttons = (btnAt >= 0 && btnAt + 1 < arguments.size())
                                    ? arguments.at(btnAt + 1) : QString();
        const int bgAt = arguments.indexOf(QStringLiteral("--bg"));
        const QString bg = (bgAt >= 0 && bgAt + 1 < arguments.size())
                               ? arguments.at(bgAt + 1) : QString();
        const int mAt = arguments.indexOf(QStringLiteral("--mouse"));
        const QString mouseNx = (mAt >= 0 && mAt + 1 < arguments.size())
                                    ? arguments.at(mAt + 1) : QString();
        const int keyboardAt = arguments.indexOf(QStringLiteral("--keyboard"));
        const QString keyboard = (keyboardAt >= 0 && keyboardAt + 1 < arguments.size())
                                     ? arguments.at(keyboardAt + 1) : QString();
        const int themeAt = arguments.indexOf(QStringLiteral("--theme"));
        const QString theme = (themeAt >= 0 && themeAt + 1 < arguments.size())
                                  ? arguments.at(themeAt + 1) : QString();
        return renderToFile(path, keys, buttons, bg, mouseNx, keyboard, theme);
    }

    if (arguments.contains(QStringLiteral("--render-settings"))) {
        const int at = arguments.indexOf(QStringLiteral("--render-settings"));
        const bool hasPath = (at + 1 < arguments.size())
                             && !arguments.at(at + 1).startsWith(QLatin1Char('-'));
        installApplicationStyle(app);
        return renderSettingsPreview(hasPath ? arguments.at(at + 1)
                                             : QStringLiteral("settings.png"));
    }

    installApplicationStyle(app);

    qInstallMessageHandler(messageHandler);
    qInfo("DesktopPet %s starting", qUtf8Printable(QApplication::applicationVersion()));
    qInfo("config dir: %s", qUtf8Printable(configDir()));

    PetWindow pet;
    pet.setWindowIcon(PetRenderer::makeIcon(64));
    pet.show();

    const int code = app.exec();
    qInfo("DesktopPet exiting with code %d", code);
    return code;
}
