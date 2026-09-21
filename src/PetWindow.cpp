#include "PetWindow.h"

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
#include <QScreen>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTimer>

#include <cmath>

namespace pet {

namespace {

// The pet is authored in a 120 x 145 canvas; this factor turns "100%" into a
// comfortably desktop-sized creature rather than a 120 px stamp.
constexpr qreal kBaseScale = 1.6;

constexpr int kFrameIntervalBusy = 16; // ms, ~60 fps while moving or excited
constexpr int kFrameIntervalIdle = 33; // ms, ~30 fps the rest of the time

constexpr qint64 kBlinkDurationMs = 150;
constexpr qint64 kSleepAfterMs = 60000;

const char *kConfigFileName = "config.json";

QString configFilePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + QLatin1Char('/') + QLatin1String(kConfigFileName);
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
    // A desktop pet must never steal focus from whatever the user is typing in.
    setFocusPolicy(Qt::NoFocus);

    loadConfig();

    m_clock.start();

    buildMenu();
    buildTray();

    m_hook = new InputHook(&m_engine, this);
    connect(m_hook, &InputHook::ruleFired, this, &PetWindow::onRuleFired);
    connect(m_hook, &InputHook::hookStatus, this, &PetWindow::onHookStatus);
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
        setMood(m_wandering ? Mood::Walk : Mood::Idle);
        if (!m_wandering && QRandomGenerator::global()->bounded(100) < 25)
            say(idleChatter().at(QRandomGenerator::global()->bounded(4)), 2200);
    });

    m_wanderTimer = new QTimer(this);
    connect(m_wanderTimer, &QTimer::timeout, this, &PetWindow::startWander);

    applyScale();

    // First run: stand near the bottom-right of the primary screen.
    if (m_firstRun) {
        if (QScreen *screen = QGuiApplication::primaryScreen()) {
            const QRect avail = screen->availableGeometry();
            const QRect full  = screen->geometry();

            // Sitting slightly below the *available* area lines the pet's feet
            // up with the top of the taskbar.  With an auto-hidden taskbar the
            // available area is the whole screen, so clamp to the physical
            // screen -- otherwise the feet hang off the bottom.
            const int x = qMax(full.left(), avail.right() - width() - 30);
            const int y = qMin(avail.bottom() - height() + 12, full.bottom() - height() + 1);
            move(x, y);
        }
    }

    qInfo("PetWindow: geometry %d,%d %dx%d (available=%dx%d full=%dx%d)",
          x(), y(), width(), height(),
          QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry().width() : -1,
          QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry().height() : -1,
          QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().width() : -1,
          QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->geometry().height() : -1);

    // Turning mapping off must take effect immediately, even if the engine
    // holds a key that was swallowed a moment ago.
    m_engine.setEnabled(m_mappingsOn);
    syncMenuState();

    m_frameTimer->start();
    m_wanderTimer->start(QRandomGenerator::global()->bounded(12000, 30000));
    m_lastInteraction = m_clock.elapsed();
}

PetWindow::~PetWindow()
{
    // Persist before the hook goes away: a normal exit from the tray menu has
    // already saved, but an exit via the window manager has not.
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
QSize preferredSizeFor(int percent)
{
    const QSize c = PetRenderer::canvasUnits();
    const qreal k = kBaseScale * percent / 100.0;
    return QSize(qRound(c.width() * k), qRound(c.height() * k));
}
} // namespace

void PetWindow::applyScale()
{
    const QSize target = preferredSizeFor(m_scalePercent);

    // Keep the pet's feet where they are when it grows or shrinks.
    const bool wasVisible = isVisible();
    const QPoint anchor(geometry().center().x(), geometry().bottom());

    setFixedSize(target);

    if (wasVisible)
        move(anchor.x() - width() / 2, anchor.y() - height() + 1);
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

    m_scalePercent = root.value(QStringLiteral("scalePercent")).toInt(100);
    if (m_scalePercent < 50 || m_scalePercent > 200)
        m_scalePercent = 100;

    m_clickThrough = root.value(QStringLiteral("clickThrough")).toBool(false);
    m_alwaysOnTop  = root.value(QStringLiteral("alwaysOnTop")).toBool(true);
    m_mappingsOn   = root.value(QStringLiteral("mappingsEnabled")).toBool(true);

    QList<MappingRule> rules;
    const QJsonArray array = root.value(QStringLiteral("rules")).toArray();
    for (const QJsonValue &value : array) {
        if (value.isObject())
            rules << MappingRule::fromJson(value.toObject());
    }
    m_engine.setRules(rules.isEmpty() ? defaultRules() : rules);

    const QJsonValue px = root.value(QStringLiteral("posX"));
    const QJsonValue py = root.value(QStringLiteral("posY"));
    if (px.isDouble() && py.isDouble()) {
        move(px.toInt(), py.toInt());
        m_firstRun = false;
    }
}

void PetWindow::saveConfig()
{
    QJsonObject root;
    root.insert(QStringLiteral("scalePercent"), m_scalePercent);
    root.insert(QStringLiteral("clickThrough"), m_clickThrough);
    root.insert(QStringLiteral("alwaysOnTop"), m_alwaysOnTop);
    root.insert(QStringLiteral("mappingsEnabled"), m_mappingsOn);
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
// Menu and tray
// ---------------------------------------------------------------------------

void PetWindow::buildMenu()
{
    m_menu = new QMenu(this);

    m_actMappings = m_menu->addAction(QStringLiteral("启用按键 / 鼠标映射"));
    m_actMappings->setCheckable(true);
    connect(m_actMappings, &QAction::toggled, this, &PetWindow::setMappingEnabled);

    QAction *edit = m_menu->addAction(QStringLiteral("编辑映射规则…"));
    connect(edit, &QAction::triggered, this, &PetWindow::openRuleEditor);

    QAction *reset = m_menu->addAction(QStringLiteral("恢复默认规则"));
    connect(reset, &QAction::triggered, this, &PetWindow::resetRules);

    m_menu->addSeparator();

    m_actOnTop = m_menu->addAction(QStringLiteral("窗口置顶"));
    m_actOnTop->setCheckable(true);
    connect(m_actOnTop, &QAction::toggled, this, &PetWindow::setAlwaysOnTop);

    m_actClickThru = m_menu->addAction(QStringLiteral("鼠标穿透（点击不挡住下层窗口）"));
    m_actClickThru->setCheckable(true);
    connect(m_actClickThru, &QAction::toggled, this, &PetWindow::setClickThrough);

    QMenu *sizeMenu = m_menu->addMenu(QStringLiteral("宠物大小"));
    auto *group = new QActionGroup(sizeMenu);
    group->setExclusive(true);
    const struct { int percent; const char *label; } sizes[] = {
        {70, "小"}, {100, "中"}, {140, "大"},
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

    m_actVisible = m_menu->addAction(QStringLiteral("显示宠物"));
    m_actVisible->setCheckable(true);
    connect(m_actVisible, &QAction::toggled, this, [this](bool on) {
        setVisible(on);
        if (on) {
            raise();
            say(QStringLiteral("我回来啦～"), 1500);
        }
    });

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
    m_tray->setIcon(PetRenderer::makeIcon(32));
    m_tray->setToolTip(QStringLiteral("桌宠 · 全局按键与鼠标映射"));
    // The very same QMenu instance backs the right-click menu on the pet, so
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

    m_actMappings->setChecked(m_mappingsOn);
    m_actClickThru->setChecked(m_clickThrough);
    m_actOnTop->setChecked(m_alwaysOnTop);
    m_actVisible->setChecked(isVisible());

    if (m_tray) {
        m_tray->setToolTip(m_mappingsOn
                               ? QStringLiteral("桌宠 · 映射已启用")
                               : QStringLiteral("桌宠 · 映射已暂停"));
    }
}

// ---------------------------------------------------------------------------
// Settings the menu drives
// ---------------------------------------------------------------------------

void PetWindow::setMappingEnabled(bool on)
{
    m_mappingsOn = on;
    m_engine.setEnabled(on);
    say(on ? QStringLiteral("映射已开启") : QStringLiteral("映射已暂停"), 1300);
    saveConfig();
    syncMenuState();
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
            // The recreated window lost the extended styles.
            const HWND hwnd = reinterpret_cast<HWND>(winId());
            LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            style |= WS_EX_TRANSPARENT | WS_EX_LAYERED;
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style);
        }
    }
    saveConfig();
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
    box.setWindowTitle(QStringLiteral("关于"));
    box.setIconPixmap(PetRenderer::makeIcon(64).pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral(
        "<b>桌宠 · 全局按键与鼠标映射</b><br><br>"
        "基于 Qt 6 + Win32 底层钩子（WH_KEYBOARD_LL / WH_MOUSE_LL）与 "
        "SendInput 实现。<br><br>"
        "· 左键拖动：移动宠物，单击可以摸摸它<br>"
        "· 右键：打开菜单<br>"
        "· 托盘图标：菜单常驻入口<br>"
        "· 映射规则保存在 <code>%1</code>").arg(configFilePath()));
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
    m_lastInteraction = m_clock.elapsed();
}

void PetWindow::onHookStatus(bool installed, const QString &detail)
{
    if (installed) {
        qInfo("PetWindow: mapping ready (%d rules, enabled=%d)",
              int(m_engine.rules().size()), int(m_mappingsOn));
        say(QStringLiteral("映射已就绪"), 1600);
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
    const bool busy = (m_mood == Mood::Walk || m_mood == Mood::Happy
                       || m_mood == Mood::Drag || m_mood == Mood::Surprised);
    const int wanted = busy ? kFrameIntervalBusy : kFrameIntervalIdle;
    if (m_frameTimer && m_frameTimer->interval() != wanted)
        m_frameTimer->setInterval(wanted);
}

void PetWindow::scheduleBlink()
{
    // Irregular intervals read as alive; a fixed period reads as a metronome.
    const int delay = QRandomGenerator::global()->bounded(2200, 6200);
    m_blinkTimer->start(delay);
}

void PetWindow::say(const QString &text, int holdMs)
{
    m_bubble = text;
    m_bubbleUntil = m_clock.elapsed() + holdMs;
    m_bubbleHold = qMax(1, holdMs);
}

void PetWindow::updateGaze()
{
    if (m_mood == Mood::Sleep) {
        m_frame.gaze = QPointF(0.0, 0.0);
        return;
    }

    const QPoint center = mapToGlobal(rect().center());
    const QPoint cursor = QCursor::pos();
    const qreal dx = cursor.x() - center.x();
    const qreal dy = cursor.y() - center.y();
    const qreal len = std::hypot(dx, dy);
    if (len < 1.0) {
        m_frame.gaze = QPointF(0.0, 0.0);
        return;
    }

    // Pupils saturate once the cursor is a screen-width away, so they are
    // always visibly tracking rather than pinned to a corner.
    const qreal reach = qMin(1.0, len / 340.0);
    m_frame.gaze = QPointF(dx / len * reach, dy / len * reach * 0.85);
}

void PetWindow::tick()
{
    const qint64 now = m_clock.elapsed();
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

    // --- wander -----------------------------------------------------------
    if (m_mood == Mood::Walk)
        wanderStep();

    // --- fall asleep when ignored ----------------------------------------
    if (m_mood == Mood::Idle && !m_dragging && !m_wandering
        && now - m_lastInteraction > kSleepAfterMs) {
        setMood(Mood::Sleep);
        say(QStringLiteral("Zzz…"), 3000);
    }

    // --- mood-driven motion ----------------------------------------------
    qreal hop = 0.0;
    qreal walkPhase = 0.0;
    switch (m_mood) {
    case Mood::Walk:
        hop = qAbs(std::sin(t * 8.0)) * 0.10;
        walkPhase = t * 9.0;
        break;
    case Mood::Happy:
        hop = qAbs(std::sin(t * 6.5)) * 0.24;
        break;
    case Mood::Surprised:
        hop = qAbs(std::sin(t * 3.0)) * 0.12;
        break;
    default:
        break;
    }
    m_frame.hop = hop;
    m_frame.walkPhase = walkPhase;
    m_frame.mood = m_mood;

    updateGaze();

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
    if (m_mood == Mood::Idle && m_bubble.isEmpty()
        && now - m_lastInteraction > 45000
        && QRandomGenerator::global()->bounded(1000) < 2) {
        const int i = QRandomGenerator::global()->bounded(4);
        say(idleChatter().at(i), 2600);
        m_lastInteraction = now;
    }

    update();
}

// ---------------------------------------------------------------------------
// Wandering
// ---------------------------------------------------------------------------

void PetWindow::startWander()
{
    if (m_dragging || m_clickThrough || m_mood == Mood::Sleep)
        return;

    QScreen *screen = QGuiApplication::screenAt(frameGeometry().center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;

    const QRect avail = screen->availableGeometry();
    const int minX = avail.left() - width() / 3;
    const int maxX = avail.right() - width() * 2 / 3;
    if (maxX <= minX)
        return;

    m_wanderTargetX = QRandomGenerator::global()->bounded(minX, maxX);
    m_wandering = true;
    setMood(Mood::Walk);
    m_lastInteraction = m_clock.elapsed();

    m_wanderTimer->start(QRandomGenerator::global()->bounded(9000, 26000));
}

void PetWindow::stopWander()
{
    m_wandering = false;
    if (m_mood == Mood::Walk)
        setMood(Mood::Idle);
}

void PetWindow::wanderStep()
{
    const int cx = x();
    const int remaining = m_wanderTargetX - cx;
    constexpr int kStep = 3;

    if (qAbs(remaining) <= kStep) {
        move(m_wanderTargetX, y());
        stopWander();
        if (QRandomGenerator::global()->bounded(100) < 30)
            say(QStringLiteral("到啦～"), 1400);
        return;
    }

    move(cx + (remaining > 0 ? kStep : -kStep), y());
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
        stopWander();
        setMood(Mood::Drag);
        m_lastInteraction = m_clock.elapsed();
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
        m_lastInteraction = m_clock.elapsed();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void PetWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        m_lastInteraction = m_clock.elapsed();

        if (m_dragMoved) {
            setMood(Mood::Idle);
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
    m_lastInteraction = m_clock.elapsed();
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
    // Closing the pet only hides it; the tray icon is the way out.
    if (m_tray && m_tray->isVisible()) {
        hide();
        syncMenuState();
        event->ignore();
        return;
    }
    saveConfig();
    QWidget::closeEvent(event);
}

} // namespace pet
