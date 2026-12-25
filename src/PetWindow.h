#pragma once

// ---------------------------------------------------------------------------
// The desk scene window: a frameless, always-on-top, per-pixel-transparent
// window showing the cat, the keyboard and the mouse.
//
// It listens to the global hook and turns what the user is doing into paw
// positions.  The remapping engine rides along on the same hook, but it is a
// separate feature and is off by default.
// ---------------------------------------------------------------------------

#include "MappingEngine.h"
#include "PetRenderer.h"

#include <QElapsedTimer>
#include <QPoint>
#include <QSet>
#include <QWidget>

class QMenu;
class QActionGroup;
class QSystemTrayIcon;
class QTimer;

namespace pet {

class InputHook;

class PetWindow : public QWidget {
    Q_OBJECT

public:
    explicit PetWindow(QWidget *parent = nullptr);
    ~PetWindow() override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    // --- input driven ------------------------------------------------------
    void onKeyActivity(quint32 vk, bool down);
    void onMouseButtonActivity(int btn, bool down);

    // --- animation --------------------------------------------------------
    void tick();
    void scheduleBlink();
    void setMood(Mood mood, int holdMs = 0);
    void say(const QString &text, int holdMs = 1200);
    void updateGaze(const QPointF &cursorPosition);
    void updateFrameInterval();
    void updatePaws(qreal dtSeconds, const QPointF &cursorPosition);
    QPointF normalizedCursorPosition() const;
    QPointF cursorToPadPosition(const QPointF &cursorPosition) const;

    // --- configuration ----------------------------------------------------
    void buildMenu();
    void buildTray();
    void loadConfig();
    void saveConfig();
    void applyScale();
    void moveToDefaultPosition();
    void ensureOnScreen();
    void setClickThrough(bool on);
    void setAlwaysOnTop(bool on);
    void setMappingEnabled(bool on);
    void setKeyboardStyle(KeyboardStyle style);
    void setCatTheme(CatTheme theme);
    void setScalePercent(int percent);
    void openRuleEditor();
    void resetRules();
    void showAbout();
    void quitApp();

    void onRuleFired(const QString &name, const QString &action);
    void onHookStatus(bool installed, const QString &detail);
    void syncMenuState();

    // --- fullscreen yielding -----------------------------------------------
    void pollForeground();
    void applyVisibility();
    void setAutoHideFullscreen(bool on);
    void toggleAutoStart(bool on);

    MappingEngine m_engine;
    InputHook    *m_hook = nullptr;

    QTimer *m_frameTimer = nullptr;
    QTimer *m_blinkTimer = nullptr;
    QTimer *m_moodTimer  = nullptr;
    QTimer *m_focusTimer = nullptr;

    QSystemTrayIcon *m_tray = nullptr;
    QMenu           *m_menu = nullptr;

    QAction *m_actMappings  = nullptr;
    QAction *m_actAutoHide  = nullptr;
    QAction *m_actAutoStart = nullptr;
    QAction *m_actClickThru = nullptr;
    QAction *m_actOnTop     = nullptr;
    QAction *m_actVisible   = nullptr;
    QActionGroup *m_keyboardStyleGroup = nullptr;
    QActionGroup *m_catThemeGroup      = nullptr;

    QElapsedTimer m_clock;
    qint64        m_lastTick = 0;
    PetFrame      m_frame;

    // --- live input state ---------------------------------------------------
    QSet<quint32> m_pressedKeys;
    // Insertion-ordered, so the paw reaches for the most recent key still held
    // rather than an arbitrary one from the set.
    QList<quint32> m_pressOrder;

    // --- transient state ---------------------------------------------------
    Mood   m_mood      = Mood::Idle;
    qint64 m_moodUntil = 0;
    bool   m_blinking  = false;
    qint64 m_blinkStart = 0;
    qint64 m_lastActivity = 0;

    bool   m_dragging  = false;
    QPoint m_dragOffset;
    bool   m_dragMoved = false;

    // Animation state.  Targets come from the input, positions are eased
    // towards them so nothing teleports.
    QPointF m_leftPawPos;
    QPointF m_leftPawTarget;
    qreal   m_leftPawPress = 0.0;

    QPointF m_mousePos;          // the mouse on its pad
    QRectF  m_mouseTravel;       // cached from the renderer
    qreal   m_rightPawPress = 0.0;

    QString m_bubble;
    qint64  m_bubbleUntil = 0;
    qint64  m_bubbleHold  = 1200;

    // --- persisted settings ------------------------------------------------
    int  m_scalePercent = 70;
    bool m_clickThrough = false;
    bool m_alwaysOnTop  = true;
    bool m_mappingsOn   = false; // the remapper is opt-in
    bool m_autoHideFullscreen = true;
    KeyboardStyle m_keyboardStyle = KeyboardStyle::Full;
    CatTheme      m_catTheme      = CatTheme::Blue;
    QStringList m_typingApps;

    // "The user wants the pet on screen" and "the pet is actually on screen"
    // are two different things.  Keeping them apart is what stops the
    // foreground poll from undoing the menu's show/hide toggle.
    bool m_userWantsVisible = true;
    bool m_autoHidden       = false;
    bool m_firstRun     = true;
};

} // namespace pet
