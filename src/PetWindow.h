#pragma once

// ---------------------------------------------------------------------------
// The pet itself: a frameless, always-on-top, per-pixel-transparent window
// that wanders around the desktop and reacts to the remapping engine.
// ---------------------------------------------------------------------------

#include "MappingEngine.h"
#include "PetRenderer.h"

#include <QElapsedTimer>
#include <QPoint>
#include <QWidget>

class QMenu;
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
    // --- animation --------------------------------------------------------
    void tick();
    void scheduleBlink();
    void setMood(Mood mood, int holdMs = 0);
    void say(const QString &text, int holdMs = 1200);
    void updateGaze();
    void updateFrameInterval();

    // --- desktop behaviour ------------------------------------------------
    void startWander();
    void stopWander();
    void wanderStep();

    // --- configuration ----------------------------------------------------
    void buildMenu();
    void buildTray();
    void loadConfig();
    void saveConfig();
    void applyScale();
    void setClickThrough(bool on);
    void setAlwaysOnTop(bool on);
    void setMappingEnabled(bool on);
    void setScalePercent(int percent);
    void openRuleEditor();
    void resetRules();
    void showAbout();
    void quitApp();

    // --- engine wiring ----------------------------------------------------
    void onRuleFired(const QString &name, const QString &action);
    void onHookStatus(bool installed, const QString &detail);
    void syncMenuState();

    MappingEngine m_engine;
    InputHook    *m_hook = nullptr;

    QTimer *m_frameTimer  = nullptr;
    QTimer *m_blinkTimer  = nullptr;
    QTimer *m_moodTimer   = nullptr;
    QTimer *m_wanderTimer = nullptr;

    QSystemTrayIcon *m_tray = nullptr;
    QMenu           *m_menu = nullptr;

    // Checkable actions, kept so the tray menu and the right-click menu (which
    // are the same QMenu) plus the config file stay in agreement.
    QAction *m_actMappings   = nullptr;
    QAction *m_actClickThru  = nullptr;
    QAction *m_actOnTop      = nullptr;
    QAction *m_actVisible    = nullptr;

    QElapsedTimer m_clock;
    PetFrame      m_frame;

    // --- transient state ---------------------------------------------------
    Mood   m_mood       = Mood::Idle;
    qint64 m_moodUntil  = 0;      // ms on m_clock
    bool   m_blinking   = false;
    qint64 m_blinkStart = 0;
    qint64 m_lastInteraction = 0;

    bool   m_dragging   = false;
    QPoint m_dragOffset;
    bool   m_dragMoved  = false;

    QString m_bubble;
    qint64  m_bubbleUntil = 0;
    qint64  m_bubbleHold  = 1200; // total display time, used to compute the fade

    bool m_wandering     = false;
    int  m_wanderTargetX = 0;

    // --- persisted settings ------------------------------------------------
    int  m_scalePercent = 100;
    bool m_clickThrough = false;
    bool m_alwaysOnTop  = true;
    bool m_mappingsOn   = true;
    bool m_firstRun     = true;
};

} // namespace pet
