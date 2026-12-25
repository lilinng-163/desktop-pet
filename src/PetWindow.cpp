#include "PetWindow.h"

#include "AutoStart.h"
#include "ForegroundWatcher.h"
#include "InputHook.h"
#include "MappingDialog.h"

#include "Win32Header.h" // after the Qt / project headers: see the note there

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QStringList>
#include <QScreen>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTimer>

#include <cmath>

namespace pet {

namespace {

// "100%" is relative to the screen the pet is on, not a fixed pixel count.
// Width and height caps are both applied so landscape, portrait and ultrawide
// displays keep the same visual weight.  The minimum protects key legends on
// very small screens from becoming completely unreadable.
constexpr qreal kScreenWidthAt100  = 0.22;
constexpr qreal kScreenHeightAt100 = 0.24;
constexpr int   kMinimumWindowWidth = 210;

constexpr int kFrameIntervalBusy = 16;  // ms, ~60 fps while typing or moving
constexpr int kFrameIntervalIdle = 33;  // ms, ~30 fps the rest of the time

constexpr qint64 kBlinkDurationMs = 150;

// Config schema.  Version 1 was the walking desktop-pet build whose window had
// a completely different shape, so its saved position has to be discarded.
// Version 3 changed the shipped defaults (small, bottom right), and a config
// written before that still carries the old 100% size and a centred position --
// which would quietly override the new defaults and make the change invisible.
constexpr int kConfigVersion = 3;

// Shipped defaults for a fresh install.
constexpr int kDefaultScalePercent = 70;
constexpr int kDefaultMarginRight = 24;

// How quickly things chase their targets, per second.  Higher is snappier.
constexpr qreal kLeftPawEase = 22.0;  // the paw must land on the key promptly
constexpr qreal kMouseEase   = 30.0;  // tight enough that a fast swipe still tracks

QString configFilePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/config.json");
}

QStringList idleChatter()
{
    return {
        QStringLiteral("在忙什么呀？"),
        QStringLiteral("记得多喝水～"),
        QStringLiteral("眼睛也要休息哦"),
        QStringLiteral("我一直都在这里"),
    };
}

// Frame-rate independent easing factor for an exponential approach.
qreal easeFactor(qreal rate, qreal dt)
{
    return 1.0 - std::exp(-rate * dt);
}

QPointF mirroredCursorPosition(const QPointF &screenPosition)
{
    return QPointF(1.0 - screenPosition.x(), 1.0 - screenPosition.y());
}

} // namespace

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

PetWindow::PetWindow(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(QStringLiteral("桌宠"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    // The overlay must never steal focus from whatever the user is typing in.
    setFocusPolicy(Qt::NoFocus);

    loadConfig();

    m_clock.start();

    m_mouseTravel = PetRenderer::mouseTravelRect();
    m_mousePos = PetRenderer::mouseRestPosition();

    m_frame.keyboardStyle = m_keyboardStyle;
    m_frame.theme = m_catTheme;
    m_frame.body = PetRenderer::themeBodyColor(m_catTheme);
    m_leftPawPos = PetRenderer::leftPawRestPosition(m_keyboardStyle);
    m_leftPawTarget = m_leftPawPos;

    buildMenu();
    buildTray();

    m_hook = new InputHook(&m_engine, this);
    connect(m_hook, &InputHook::ruleFired, this, &PetWindow::onRuleFired);
    connect(m_hook, &InputHook::hookStatus, this, &PetWindow::onHookStatus);
    connect(m_hook, &InputHook::keyActivity, this, &PetWindow::onKeyActivity);
    connect(m_hook, &InputHook::mouseButtonActivity,
            this, &PetWindow::onMouseButtonActivity);
    m_hook->start();

    m_frameTimer = new QTimer(this);
    m_frameTimer->setTimerType(Qt::PreciseTimer);
    m_frameTimer->setInterval(kFrameIntervalIdle);
    connect(m_frameTimer, &QTimer::timeout, this, &PetWindow::tick);

    m_blinkTimer = new QTimer(this);
    m_blinkTimer->setSingleShot(true);
    connect(m_blinkTimer, &QTimer::timeout, this, [this] {
        m_blinking = true;
        m_blinkStart = m_clock.elapsed();
    });
    scheduleBlink();

    m_moodTimer = new QTimer(this);
    m_moodTimer->setSingleShot(true);
    connect(m_moodTimer, &QTimer::timeout, this, [this] {
        setMood(Mood::Idle);
        if (QRandomGenerator::global()->bounded(100) < 25)
            say(idleChatter().at(QRandomGenerator::global()->bounded(4)), 2200);
    });

    // The foreground window is polled rather than hooked: there is no cheap
    // event for "the thing on screen changed", and two Win32 calls twice a
    // second cost nothing.
    m_focusTimer = new QTimer(this);
    m_focusTimer->setInterval(500);
    connect(m_focusTimer, &QTimer::timeout, this, &PetWindow::pollForeground);
    m_focusTimer->start();

    applyScale();

    // First run: the bottom right of the primary screen.
    if (m_firstRun)
        moveToDefaultPosition();
    else
        ensureOnScreen();

    // Keep the physical footprint proportional when resolution, DPI, taskbar
    // geometry or connected displays change while the pet is running.
    const auto rescaleForScreens = [this] {
        applyScale();
        ensureOnScreen();
        saveConfig();
    };
    for (QScreen *screen : QGuiApplication::screens()) {
        connect(screen, &QScreen::availableGeometryChanged,
                this, [rescaleForScreens](const QRect &) { rescaleForScreens(); });
    }
    connect(qGuiApp, &QGuiApplication::screenAdded, this,
            [this, rescaleForScreens](QScreen *screen) {
                connect(screen, &QScreen::availableGeometryChanged,
                        this, [rescaleForScreens](const QRect &) { rescaleForScreens(); });
                rescaleForScreens();
            });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this,
            [this, rescaleForScreens](QScreen *) {
                QTimer::singleShot(0, this, rescaleForScreens);
            });

    m_engine.setEnabled(m_mappingsOn);
    syncMenuState();

    qInfo("PetWindow: scene %dx%d at %d,%d (%d rules, mapping %s)",
          width(), height(), x(), y(), int(m_engine.rules().size()),
          m_mappingsOn ? "on" : "off");

    m_frameTimer->start();
    m_lastActivity = m_clock.elapsed();
    m_lastTick = m_clock.elapsed();
}

PetWindow::~PetWindow()
{
    saveConfig();

    if (m_frameTimer)
        m_frameTimer->stop();
    if (m_hook) {
        m_hook->stop();
        delete m_hook;
        m_hook = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Sizing and configuration
// ---------------------------------------------------------------------------

namespace {
QSize preferredSizeFor(int percent, const QRect &available)
{
    const QSize c = PetRenderer::canvasUnits();
    if (c.isEmpty() || available.isEmpty())
        return c;

    const qreal widthScale = available.width() * kScreenWidthAt100 / c.width();
    const qreal heightScale = available.height() * kScreenHeightAt100 / c.height();
    const qreal requested = qMin(widthScale, heightScale) * percent / 100.0;
    const qreal minimum = qreal(kMinimumWindowWidth) / c.width();
    const qreal k = qMax(minimum, requested);
    return QSize(qRound(c.width() * k), qRound(c.height() * k));
}
} // namespace

void PetWindow::applyScale()
{
    QScreen *screen = QGuiApplication::screenAt(geometry().center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
    const QSize target = preferredSizeFor(m_scalePercent, available);

    // Keep the scene's bottom edge where it is when it grows or shrinks.
    const bool wasVisible = isVisible();
    const QPoint anchor(geometry().center().x(), geometry().bottom());

    setFixedSize(target);

    if (wasVisible)
        move(anchor.x() - width() / 2, anchor.y() - height() + 1);
}

void PetWindow::moveToDefaultPosition()
{
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;

    const QRect avail = screen->availableGeometry();
    const QRect full  = screen->geometry();

    // Slightly below the available area lines the cat's feet up with the top
    // of the taskbar.  Clamp to the physical screen when the taskbar is hidden
    // so the feet never hang outside the display.
    const int targetX = qMax(full.left(), avail.right() - width() - kDefaultMarginRight);
    const int targetY = qMin(avail.bottom() - height() + 10,
                             full.bottom() - height() + 1);
    move(targetX, targetY);
}

void PetWindow::ensureOnScreen()
{
    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty())
        return;

    const QRect wanted(pos(), size());
    QScreen *bestScreen = nullptr;
    qint64 bestOverlap = 0;

    // Choose the screen containing the largest part of the saved window.  A
    // zero overlap means the coordinates belong to a monitor that is no
    // longer connected, which is the common laptop/desktop-layout case.
    for (QScreen *screen : screens) {
        const QRect overlap = wanted.intersected(screen->geometry());
        const qint64 area = qint64(qMax(0, overlap.width()))
                            * qint64(qMax(0, overlap.height()));
        if (area > bestOverlap) {
            bestOverlap = area;
            bestScreen = screen;
        }
    }

    if (!bestScreen) {
        qInfo("PetWindow: saved position %d,%d is off-screen; returning to primary display",
              x(), y());
        moveToDefaultPosition();
        return;
    }

    // A resolution or taskbar change may leave only part of the pet visible.
    // Keep the whole scene inside the physical display while preserving its
    // position whenever it already fits.
    const QRect bounds = bestScreen->geometry();
    const int maxX = qMax(bounds.left(), bounds.right() - width() + 1);
    const int maxY = qMax(bounds.top(), bounds.bottom() - height() + 1);
    const QPoint clamped(qBound(bounds.left(), x(), maxX),
                         qBound(bounds.top(), y(), maxY));
    if (clamped != pos()) {
        qInfo("PetWindow: clamped saved position %d,%d to %d,%d on '%s'",
              x(), y(), clamped.x(), clamped.y(), qUtf8Printable(bestScreen->name()));
        move(clamped);
    }
}

void PetWindow::loadConfig()
{
    QFile file(configFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        m_engine.setRules(defaultRules());
        return;
    }

    const QByteArray raw = file.readAll();
    file.close();

    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        m_engine.setRules(defaultRules());
        return;
    }

    const QJsonObject root = doc.object();
    const int version = root.value(QStringLiteral("version")).toInt(1);

    // Only a config written by this build gets to dictate size and position;
    // anything older falls through to the current defaults.
    const bool currentSchema = (version >= kConfigVersion);

    if (currentSchema) {
        m_scalePercent = root.value(QStringLiteral("scalePercent")).toInt(kDefaultScalePercent);
        if (m_scalePercent < 50 || m_scalePercent > 200)
            m_scalePercent = kDefaultScalePercent;
    } else {
        m_scalePercent = kDefaultScalePercent;
    }

    m_clickThrough = root.value(QStringLiteral("clickThrough")).toBool(false);
    m_alwaysOnTop  = root.value(QStringLiteral("alwaysOnTop")).toBool(true);

    // Default *off*: the visualiser is the point, the remapper is a bonus.
    m_mappingsOn = root.value(QStringLiteral("mappingsEnabled")).toBool(false);

    m_autoHideFullscreen =
        root.value(QStringLiteral("autoHideFullscreen")).toBool(true);

    const int keyboardStyle = root.value(QStringLiteral("keyboardStyle"))
                                  .toInt(int(KeyboardStyle::Full));
    if (keyboardStyle >= int(KeyboardStyle::Wasd)
        && keyboardStyle <= int(KeyboardStyle::Full)) {
        m_keyboardStyle = KeyboardStyle(keyboardStyle);
    }

    const int catTheme = root.value(QStringLiteral("catTheme"))
                             .toInt(int(CatTheme::Blue));
    if (catTheme >= int(CatTheme::Blue)
        && catTheme <= int(CatTheme::Cream)) {
        m_catTheme = CatTheme(catTheme);
    }

    m_typingApps = defaultTypingApps();
    const QJsonArray apps = root.value(QStringLiteral("typingApps")).toArray();
    for (const QJsonValue &value : apps) {
        const QString name = value.toString().trimmed().toLower();
        if (!name.isEmpty() && !m_typingApps.contains(name))
            m_typingApps.append(name);
    }

    QList<MappingRule> rules;
    const QJsonArray array = root.value(QStringLiteral("rules")).toArray();
    for (const QJsonValue &value : array) {
        if (value.isObject())
            rules << MappingRule::fromJson(value.toObject());
    }
    m_engine.setRules(rules.isEmpty() ? defaultRules() : rules);

    if (currentSchema) {
        const QJsonValue px = root.value(QStringLiteral("posX"));
        const QJsonValue py = root.value(QStringLiteral("posY"));
        if (px.isDouble() && py.isDouble()) {
            move(px.toInt(), py.toInt());
            m_firstRun = false;
        }
    }
    // Older configs keep their rules and their toggles but lose their size and
    // position, and fall through to the first-run defaults.
}

void PetWindow::saveConfig()
{
    QJsonObject root;
    root.insert(QStringLiteral("version"), kConfigVersion);
    root.insert(QStringLiteral("scalePercent"), m_scalePercent);
    root.insert(QStringLiteral("clickThrough"), m_clickThrough);
    root.insert(QStringLiteral("alwaysOnTop"), m_alwaysOnTop);
    root.insert(QStringLiteral("mappingsEnabled"), m_mappingsOn);
    root.insert(QStringLiteral("autoHideFullscreen"), m_autoHideFullscreen);
    root.insert(QStringLiteral("keyboardStyle"), int(m_keyboardStyle));
    root.insert(QStringLiteral("catTheme"), int(m_catTheme));
    root.insert(QStringLiteral("typingApps"), QJsonArray::fromStringList(m_typingApps));
    root.insert(QStringLiteral("posX"), pos().x());
    root.insert(QStringLiteral("posY"), pos().y());

    QJsonArray rules;
    for (const MappingRule &rule : m_engine.rules())
        rules.append(rule.toJson());
    root.insert(QStringLiteral("rules"), rules);

    QFile file(configFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.close();
}

// ---------------------------------------------------------------------------
// Input -> paws
// ---------------------------------------------------------------------------

void PetWindow::onKeyActivity(quint32 vk, bool down)
{
    m_lastActivity = m_clock.elapsed();

    if (down) {
        m_pressedKeys.insert(vk);
        m_pressOrder.removeAll(vk);
        m_pressOrder.append(vk);

        // Only keys that are actually on the drawn board can be reached.
        if (PetRenderer::hasKey(m_keyboardStyle, vk))
            m_leftPawTarget = PetRenderer::keyCentre(m_keyboardStyle, vk);
    } else {
        m_pressedKeys.remove(vk);
        m_pressOrder.removeAll(vk);
        while (!m_pressOrder.isEmpty()
               && !PetRenderer::hasKey(m_keyboardStyle, m_pressOrder.last())) {
            m_pressOrder.removeLast();
        }
        if (m_pressOrder.isEmpty())
            m_leftPawTarget = PetRenderer::leftPawRestPosition(m_keyboardStyle);
        else
            m_leftPawTarget = PetRenderer::keyCentre(m_keyboardStyle, m_pressOrder.last());
    }
}

void PetWindow::onMouseButtonActivity(int btn, bool down)
{
    if (btn < 0 || btn >= MBtnCount)
        return;
    m_lastActivity = m_clock.elapsed();
    m_frame.mouseButtons[btn] = down;
}

// One shared 0..1 coordinate for every cursor-driven expression.  Reading it
// once per frame keeps the eyes, the mouse and the right paw in the same point
// of view even during a fast cursor movement.
QPointF PetWindow::normalizedCursorPosition() const
{
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return QPointF(0.5, 0.5);

    // The virtual desktop, so a multi-monitor setup still spans the full range
    // instead of pinning the mouse to one edge whenever the pointer leaves the
    // primary screen.
    const QRect virt = screen->virtualGeometry();
    if (virt.width() <= 0 || virt.height() <= 0)
        return QPointF(0.5, 0.5);

    const QPoint cursor = QCursor::pos();
    const qreal width = qMax(1, virt.width() - 1);
    const qreal height = qMax(1, virt.height() - 1);
    return QPointF(qBound(0.0, (cursor.x() - virt.left()) / width, 1.0),
                   qBound(0.0, (cursor.y() - virt.top()) / height, 1.0));
}

// The cat faces the user across the desk, so its physical left/right and
// forward/backward directions are the mirror of the screen coordinates.  This
// is the established mouse behaviour; the eyes use the same mapping below.
QPointF PetWindow::cursorToPadPosition(const QPointF &cursorPosition) const
{
    const QPointF mirrored = mirroredCursorPosition(cursorPosition);
    return QPointF(m_mouseTravel.left() + mirrored.x() * m_mouseTravel.width(),
                   m_mouseTravel.top() + mirrored.y() * m_mouseTravel.height());
}

void PetWindow::updatePaws(qreal dt, const QPointF &cursorPosition)
{
    // --- left paw: chase the key, press while anything is held -------------
    m_leftPawPos += (m_leftPawTarget - m_leftPawPos) * easeFactor(kLeftPawEase, dt);

    const bool holdingKey = !m_pressedKeys.isEmpty();
    m_leftPawPress += ((holdingKey ? 1.0 : 0.0) - m_leftPawPress) * easeFactor(30.0, dt);

    // --- the mouse itself follows the cursor --------------------------------
    const QPointF wanted = cursorToPadPosition(cursorPosition);
    m_mousePos += (wanted - m_mousePos) * easeFactor(kMouseEase, dt);

    // --- right paw presses with any button ----------------------------------
    const bool anyButton = m_frame.mouseButtons[MBtnLeft] || m_frame.mouseButtons[MBtnRight]
                           || m_frame.mouseButtons[MBtnMiddle] || m_frame.mouseButtons[MBtnX1]
                           || m_frame.mouseButtons[MBtnX2];
    m_rightPawPress += ((anyButton ? 1.0 : 0.0) - m_rightPawPress) * easeFactor(30.0, dt);
}

// ---------------------------------------------------------------------------
// Menu and tray
// ---------------------------------------------------------------------------

void PetWindow::buildMenu()
{
    m_menu = new QMenu(this);

    m_actVisible = m_menu->addAction(QStringLiteral("显示桌宠"));
    m_actVisible->setCheckable(true);
    connect(m_actVisible, &QAction::toggled, this, [this](bool on) {
        m_userWantsVisible = on;
        applyVisibility();
        if (on) {
            raise();
            say(QStringLiteral("我回来啦～"), 1500);
        }
    });

    m_menu->addSeparator();

    m_actMappings = m_menu->addAction(QStringLiteral("启用按键 / 鼠标映射（改键）"));
    m_actMappings->setCheckable(true);
    m_actMappings->setToolTip(QStringLiteral("默认关闭。开启后按键会被替换成别的动作，而不只是显示出来。"));
    connect(m_actMappings, &QAction::toggled, this, &PetWindow::setMappingEnabled);

    QAction *edit = m_menu->addAction(QStringLiteral("编辑映射规则…"));
    connect(edit, &QAction::triggered, this, &PetWindow::openRuleEditor);

    QAction *reset = m_menu->addAction(QStringLiteral("恢复默认规则"));
    connect(reset, &QAction::triggered, this, &PetWindow::resetRules);

    m_menu->addSeparator();

    m_actOnTop = m_menu->addAction(QStringLiteral("窗口置顶"));
    m_actOnTop->setCheckable(true);
    connect(m_actOnTop, &QAction::toggled, this, &PetWindow::setAlwaysOnTop);

    m_actAutoHide = m_menu->addAction(QStringLiteral("全屏时自动隐藏（编辑器/终端除外）"));
    m_actAutoHide->setCheckable(true);
    connect(m_actAutoHide, &QAction::toggled, this, &PetWindow::setAutoHideFullscreen);

    m_actAutoStart = m_menu->addAction(QStringLiteral("开机自动启动"));
    m_actAutoStart->setCheckable(true);
    connect(m_actAutoStart, &QAction::toggled, this, &PetWindow::toggleAutoStart);

    m_actClickThru = m_menu->addAction(QStringLiteral("鼠标穿透（点击不挡住下层窗口）"));
    m_actClickThru->setCheckable(true);
    connect(m_actClickThru, &QAction::toggled, this, &PetWindow::setClickThrough);

    QMenu *keyboardMenu = m_menu->addMenu(QStringLiteral("键盘样式"));
    m_keyboardStyleGroup = new QActionGroup(keyboardMenu);
    m_keyboardStyleGroup->setExclusive(true);
    const struct { KeyboardStyle style; const char *label; } styles[] = {
        {KeyboardStyle::Wasd, "游戏区（WASD + 鼠标）"},
        {KeyboardStyle::Left, "主键区（无方向键）"},
        {KeyboardStyle::Full, "完整键盘"},
    };
    for (const auto &entry : styles) {
        QAction *action = keyboardMenu->addAction(QString::fromUtf8(entry.label));
        action->setCheckable(true);
        action->setData(int(entry.style));
        action->setChecked(entry.style == m_keyboardStyle);
        m_keyboardStyleGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, action] {
            setKeyboardStyle(KeyboardStyle(action->data().toInt()));
        });
    }

    QMenu *themeMenu = m_menu->addMenu(QStringLiteral("猫咪配色"));
    m_catThemeGroup = new QActionGroup(themeMenu);
    m_catThemeGroup->setExclusive(true);
    const struct { CatTheme theme; const char *label; } themes[] = {
        {CatTheme::Blue,   "晴空蓝白（默认）"},
        {CatTheme::Ginger, "奶油橘猫"},
        {CatTheme::Tuxedo, "奶牛黑猫"},
        {CatTheme::Cream,  "樱花奶油"},
    };
    for (const auto &entry : themes) {
        QAction *action = themeMenu->addAction(QString::fromUtf8(entry.label));
        action->setCheckable(true);
        action->setData(int(entry.theme));
        action->setChecked(entry.theme == m_catTheme);
        m_catThemeGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, action] {
            setCatTheme(CatTheme(action->data().toInt()));
        });
    }

    QMenu *sizeMenu = m_menu->addMenu(QStringLiteral("显示大小"));
    auto *group = new QActionGroup(sizeMenu);
    group->setExclusive(true);
    const struct { int percent; const char *label; } sizes[] = {
        {70, "小（约 15% 屏宽）"},
        {100, "中（约 22% 屏宽）"},
        {140, "大（约 31% 屏宽）"},
    };
    for (const auto &entry : sizes) {
        QAction *action = sizeMenu->addAction(QString::fromUtf8(entry.label));
        action->setCheckable(true);
        action->setData(entry.percent);
        action->setChecked(entry.percent == m_scalePercent);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, action] {
            setScalePercent(action->data().toInt());
        });
    }

    m_menu->addSeparator();

    QAction *about = m_menu->addAction(QStringLiteral("关于"));
    connect(about, &QAction::triggered, this, &PetWindow::showAbout);

    QAction *quit = m_menu->addAction(QStringLiteral("退出"));
    connect(quit, &QAction::triggered, this, &PetWindow::quitApp);
}

void PetWindow::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    m_tray = new QSystemTrayIcon(this);
    m_tray->setIcon(PetRenderer::makeIcon(32, m_catTheme));
    m_tray->setToolTip(QStringLiteral("桌宠 · 按键鼠标可视化"));
    // The very same QMenu instance backs the right-click menu on the scene, so
    // the two can never drift out of sync.
    m_tray->setContextMenu(m_menu);
    m_tray->show();
}

void PetWindow::syncMenuState()
{
    // Programmatic updates must not re-enter the setters.
    const QSignalBlocker b1(m_actMappings);
    const QSignalBlocker b2(m_actClickThru);
    const QSignalBlocker b3(m_actOnTop);
    const QSignalBlocker b4(m_actVisible);
    const QSignalBlocker b5(m_actAutoHide);
    const QSignalBlocker b6(m_actAutoStart);

    m_actMappings->setChecked(m_mappingsOn);
    m_actAutoHide->setChecked(m_autoHideFullscreen);
    // Read the registry rather than a cached flag: the installer, Task Manager
    // and the user's own regedit can all change this behind our back.
    m_actAutoStart->setChecked(isAutoStartEnabled());
    m_actClickThru->setChecked(m_clickThrough);
    m_actOnTop->setChecked(m_alwaysOnTop);
    m_actVisible->setChecked(m_userWantsVisible);

    if (m_keyboardStyleGroup) {
        for (QAction *action : m_keyboardStyleGroup->actions()) {
            const QSignalBlocker blocker(action);
            action->setChecked(action->data().toInt() == int(m_keyboardStyle));
        }
    }
    if (m_catThemeGroup) {
        for (QAction *action : m_catThemeGroup->actions()) {
            const QSignalBlocker blocker(action);
            action->setChecked(action->data().toInt() == int(m_catTheme));
        }
    }
}

// ---------------------------------------------------------------------------
// Settings the menu drives
// ---------------------------------------------------------------------------

void PetWindow::setMappingEnabled(bool on)
{
    m_mappingsOn = on;
    m_engine.setEnabled(on);
    say(on ? QStringLiteral("改键已开启") : QStringLiteral("改键已关闭"), 1300);
    saveConfig();
    syncMenuState();
}

void PetWindow::setKeyboardStyle(KeyboardStyle style)
{
    if (style == m_keyboardStyle)
        return;

    m_keyboardStyle = style;
    const QPointF rest = PetRenderer::leftPawRestPosition(style);
    m_leftPawPos = rest;
    m_leftPawTarget = rest;

    for (auto it = m_pressOrder.begin(); it != m_pressOrder.end();) {
        if (!PetRenderer::hasKey(style, *it))
            it = m_pressOrder.erase(it);
        else
            ++it;
    }
    if (!m_pressOrder.isEmpty()) {
        m_leftPawTarget = PetRenderer::keyCentre(style, m_pressOrder.last());
        m_leftPawPos = m_leftPawTarget;
    }

    const QString label = style == KeyboardStyle::Wasd
                              ? QStringLiteral("切到 WASD 游戏区啦")
                          : style == KeyboardStyle::Left
                              ? QStringLiteral("切到主键区啦")
                              : QStringLiteral("完整键盘回来啦");
    say(label, 1500);
    saveConfig();
    syncMenuState();
    update();
}

void PetWindow::setCatTheme(CatTheme theme)
{
    if (theme == m_catTheme)
        return;

    m_catTheme = theme;
    m_frame.theme = theme;
    m_frame.body = PetRenderer::themeBodyColor(theme);

    setWindowIcon(PetRenderer::makeIcon(64, theme));
    if (m_tray)
        m_tray->setIcon(PetRenderer::makeIcon(32, theme));

    const QString label = theme == CatTheme::Ginger ? QStringLiteral("奶油橘猫登场～")
                        : theme == CatTheme::Tuxedo ? QStringLiteral("午夜黑猫上线")
                        : theme == CatTheme::Cream  ? QStringLiteral("樱花奶油换装～")
                                                    : QStringLiteral("晴空蓝白回来啦");
    setMood(Mood::Happy, 1400);
    say(label, 1500);
    saveConfig();
    syncMenuState();
    update();
}

void PetWindow::setClickThrough(bool on)
{
    m_clickThrough = on;
    syncMenuState();

    // WS_EX_TRANSPARENT makes the window invisible to hit-testing, so clicks
    // land on whatever is underneath.  The tray icon remains the way back.
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (on)
        style |= WS_EX_TRANSPARENT | WS_EX_LAYERED;
    else
        style &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);

    if (m_tray) {
        m_tray->showMessage(QStringLiteral("桌宠"),
                            on ? QStringLiteral("已开启鼠标穿透，请从托盘图标操作")
                               : QStringLiteral("已关闭鼠标穿透"),
                            QSystemTrayIcon::Information, 2000);
    }
    saveConfig();
}

void PetWindow::setAlwaysOnTop(bool on)
{
    m_alwaysOnTop = on;
    syncMenuState();

    const bool wasVisible = isVisible();
    const QPoint where = pos();

    setWindowFlag(Qt::WindowStaysOnTopHint, on);

    // Qt recreates the native window when a flag changes, so put it back.
    if (wasVisible) {
        show();
        move(where);
        if (m_clickThrough) {
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            style |= WS_EX_TRANSPARENT | WS_EX_LAYERED;
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
        }
    }
    saveConfig();
}

void PetWindow::setAutoHideFullscreen(bool on)
{
    m_autoHideFullscreen = on;
    m_autoHidden = false;
    syncMenuState();
    applyVisibility();
    saveConfig();
}

// The one place that decides whether the pet is on screen.  Both the menu's
// show/hide and the fullscreen watcher feed into it, so neither can stomp on
// the other's decision.
void PetWindow::applyVisibility()
{
    const bool wanted = m_userWantsVisible && !m_autoHidden;
    if (isVisible() != wanted)
        setVisible(wanted);
}

void PetWindow::toggleAutoStart(bool on)
{
    if (!setAutoStartEnabled(on)) {
        say(QStringLiteral("改不了启动项"), 2200);
        // Put the checkbox back where the registry actually is.
        syncMenuState();
        return;
    }

    say(on ? QStringLiteral("已设为开机启动") : QStringLiteral("已取消开机启动"), 1600);
    saveConfig();
    syncMenuState();
}

void PetWindow::pollForeground()
{
    if (!m_autoHideFullscreen) {
        if (m_autoHidden) {
            m_autoHidden = false;
            applyVisibility();
        }
        return;
    }

    // Never treat our own window as the thing being looked at.
    const ForegroundState state = queryForeground();
    if (!state.processName.isEmpty()
        && state.processName == QCoreApplication::applicationName().toLower() + QStringLiteral(".exe")) {
        return;
    }

    const bool hide = shouldYieldToForeground(state, m_typingApps);
    if (hide != m_autoHidden) {
        m_autoHidden = hide;
        applyVisibility();
        qInfo("PetWindow: foreground '%s' (%s) fullscreen=%d typing=%d -> %s",
              qUtf8Printable(state.processName), qUtf8Printable(state.windowClass),
              int(state.fullscreen), int(state.typing),
              hide ? "hidden" : "shown");
    }
}

void PetWindow::setScalePercent(int percent)
{
    m_scalePercent = percent;
    applyScale();
    saveConfig();
}

void PetWindow::openRuleEditor()
{
    // While the editor is up the remapper must be out of the way, otherwise the
    // user cannot type the very keys they are configuring.
    m_engine.setSuspended(true);

    MappingDialog dialog(&m_engine, this);
    const int result = dialog.exec();

    m_engine.setSuspended(false);

    if (result == QDialog::Accepted) {
        m_engine.setRules(dialog.rules());
        saveConfig();
        say(QStringLiteral("规则已保存"), 1500);
    }
}

void PetWindow::resetRules()
{
    const auto answer = QMessageBox::question(
        this, QStringLiteral("恢复默认规则"),
        QStringLiteral("将丢弃当前所有映射规则，恢复为内置的默认规则。继续？"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_engine.setRules(defaultRules());
    saveConfig();
    say(QStringLiteral("已恢复默认规则"), 1600);
}

void PetWindow::showAbout()
{
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("关于桌宠"));
    box.setIconPixmap(PetRenderer::makeIcon(64, m_catTheme).pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral(
        "<div style='line-height:1.6;'>"
        "<div style='font-size:15px;font-weight:700;color:#1E3145;'>桌宠 · 键鼠可视化</div>"
        "<div style='color:#5A718A;margin-bottom:8px;'>Qt 6 + Win32 全局输入钩子实时绘制</div>"
        "猫咪的左爪会跟着你按下的键走，右爪跟着你的鼠标同步移动。<br><br>"
        "<b style='color:#2A435E;'>常用操作</b><br>"
        "· <b>左键拖动</b>：调整桌面位置<br>"
        "· <b>左键单击 / 双击</b>：摸摸互动<br>"
        "· <b>右键 / 托盘图标</b>：切换配色、键盘样式与映射规则<br><br>"
        "<span style='color:#698099;font-size:12px;'>配置文件：<code>%1</code></span>"
        "</div>").arg(configFilePath()));
    box.exec();
}

void PetWindow::quitApp()
{
    saveConfig();
    if (m_hook)
        m_hook->stop();
    if (m_tray)
        m_tray->hide();
    QApplication::quit();
}

// ---------------------------------------------------------------------------
// Engine feedback
// ---------------------------------------------------------------------------

void PetWindow::onRuleFired(const QString &name, const QString &action)
{
    setMood(Mood::Happy, 1800);
    say(QStringLiteral("%1 → %2").arg(name, action), 1500);
    m_lastActivity = m_clock.elapsed();
}

void PetWindow::onHookStatus(bool installed, const QString &detail)
{
    if (installed) {
        qInfo("PetWindow: hook ready");
        say(QStringLiteral("准备就绪"), 1400);
        return;
    }

    qWarning("PetWindow: hook install failed: %s", qUtf8Printable(detail));
    say(QStringLiteral("钩子安装失败"), 4000);
    if (m_tray) {
        m_tray->showMessage(QStringLiteral("桌宠"),
                            QStringLiteral("无法安装全局输入钩子：%1").arg(detail),
                            QSystemTrayIcon::Warning, 6000);
    }
}

// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

void PetWindow::setMood(Mood mood, int holdMs)
{
    m_mood = mood;
    if (holdMs > 0) {
        m_moodUntil = m_clock.elapsed() + holdMs;
        m_moodTimer->start(holdMs);
    } else {
        m_moodUntil = 0;
        m_moodTimer->stop();
    }
    updateFrameInterval();
}

void PetWindow::updateFrameInterval()
{
    // Typing needs a smooth paw, so anything but plain idle runs at 60 fps.
    const bool busy = (m_mood != Mood::Idle) || !m_pressedKeys.isEmpty()
                      || m_rightPawPress > 0.01 || m_leftPawPress > 0.01;
    const int wanted = busy ? kFrameIntervalBusy : kFrameIntervalIdle;
    if (m_frameTimer && m_frameTimer->interval() != wanted)
        m_frameTimer->setInterval(wanted);
}

void PetWindow::scheduleBlink()
{
    // Irregular intervals read as alive; a fixed period reads as a metronome.
    m_blinkTimer->start(QRandomGenerator::global()->bounded(2200, 6200));
}

void PetWindow::say(const QString &text, int holdMs)
{
    m_bubble = text;
    m_bubbleUntil = m_clock.elapsed() + holdMs;
    m_bubbleHold = qMax(1, holdMs);
}

void PetWindow::updateGaze(const QPointF &cursorPosition)
{
    // From the front-facing cat's view, horizontal movement is mirrored but
    // vertical movement is shared with the user: screen-up is eye-up and
    // screen-down is eye-down.  The mouse keeps its established two-axis
    // mirror; only the pupil's vertical component differs.
    const QPointF mirrored = mirroredCursorPosition(cursorPosition);
    m_frame.gaze = QPointF((mirrored.x() - 0.5) * 2.0,
                           (cursorPosition.y() - 0.5) * 2.0 * 0.85);
}

void PetWindow::tick()
{
    const qint64 now = m_clock.elapsed();
    const qreal dt = qBound(0.001, (now - m_lastTick) / 1000.0, 0.25);
    m_lastTick = now;

    const qreal t = now / 1000.0;

    m_frame.time = t;
    m_frame.breath = std::sin(t * 1.5);

    // --- blink ------------------------------------------------------------
    if (m_blinking) {
        const qreal phase = (now - m_blinkStart) / qreal(kBlinkDurationMs);
        if (phase >= 1.0) {
            m_blinking = false;
            m_frame.blink = 0.0;
            scheduleBlink();
        } else {
            m_frame.blink = phase < 0.5 ? phase * 2.0 : (1.0 - phase) * 2.0;
        }
    } else {
        m_frame.blink = 0.0;
    }

    // --- mood expiry ------------------------------------------------------
    if (m_moodUntil > 0 && now >= m_moodUntil)
        setMood(Mood::Idle);

    const QPointF cursorPosition = normalizedCursorPosition();
    updatePaws(dt, cursorPosition);
    updateFrameInterval();

    // --- publish frame state ----------------------------------------------
    m_frame.mood = m_mood;
    m_frame.theme = m_catTheme;
    m_frame.body = PetRenderer::themeBodyColor(m_catTheme);
    m_frame.keyboardStyle = m_keyboardStyle;
    m_frame.pressedKeys = m_pressedKeys;
    m_frame.leftPaw = m_leftPawPos;
    m_frame.leftPawPress = m_leftPawPress;
    m_frame.mousePos = m_mousePos;
    m_frame.rightPawPress = m_rightPawPress;

    updateGaze(cursorPosition);

    // --- speech bubble fade ----------------------------------------------
    if (!m_bubble.isEmpty() && now < m_bubbleUntil) {
        const qint64 left = m_bubbleUntil - now;
        const qreal fadeIn = qMin(1.0, (m_bubbleHold - left) / 140.0);
        const qreal fadeOut = qMin(1.0, left / 280.0);
        m_frame.bubble = m_bubble;
        m_frame.bubbleOpacity = qMax(0.0, qMin(fadeIn, fadeOut));
    } else {
        m_frame.bubble.clear();
        m_frame.bubbleOpacity = 0.0;
    }

    // --- idle chatter -----------------------------------------------------
    if (m_mood == Mood::Idle && m_bubble.isEmpty() && m_pressedKeys.isEmpty()
        && now - m_lastActivity > 45000
        && QRandomGenerator::global()->bounded(1000) < 2) {
        say(idleChatter().at(QRandomGenerator::global()->bounded(4)), 2600);
        m_lastActivity = now;
    }

    update();
}

// ---------------------------------------------------------------------------
// Painting and input
// ---------------------------------------------------------------------------

void PetWindow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    PetRenderer::render(painter, size(), m_frame);
}

void PetWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        setMood(Mood::Drag);
        m_lastActivity = m_clock.elapsed();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PetWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        const QPoint target = event->globalPosition().toPoint() - m_dragOffset;
        if ((target - pos()).manhattanLength() > 3)
            m_dragMoved = true;
        move(target);
        m_lastActivity = m_clock.elapsed();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void PetWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        m_lastActivity = m_clock.elapsed();

        if (m_dragMoved) {
            setMood(Mood::Idle);
            applyScale();
            ensureOnScreen();
            saveConfig();
        } else {
            // A click without movement counts as a pat.
            setMood(Mood::Happy, 2200);
            say(QStringLiteral("嘿嘿～"), 1600);
        }
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PetWindow::mouseDoubleClickEvent(QMouseEvent *event)
{
    m_lastActivity = m_clock.elapsed();
    setMood(Mood::Surprised, 1600);
    say(QStringLiteral("哇！"), 1400);
    event->accept();
}

void PetWindow::contextMenuEvent(QContextMenuEvent *event)
{
    syncMenuState();
    m_menu->popup(event->globalPos());
    event->accept();
}

void PetWindow::closeEvent(QCloseEvent *event)
{
    // Closing the scene only hides it; the tray icon is the way out.
    if (m_tray && m_tray->isVisible()) {
        m_userWantsVisible = false;
        applyVisibility();
        syncMenuState();
        event->ignore();
        return;
    }
    saveConfig();
    QWidget::closeEvent(event);
}

} // namespace pet
