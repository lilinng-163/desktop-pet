#pragma once

// ---------------------------------------------------------------------------
// Rule editor: a table of every mapping plus a detail form.
// ---------------------------------------------------------------------------

#include "MappingRule.h"

#include <QDialog>
#include <QList>
#include <QPushButton>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

namespace pet {

class MappingEngine;

// A button that swallows the next key press and reports it as a virtual-key
// code.  Used for the trigger side of a rule, where any key on the keyboard
// must be reachable -- including keys that do not exist in a combo box.
class KeyCaptureButton : public QPushButton {
    Q_OBJECT

public:
    explicit KeyCaptureButton(QWidget *parent = nullptr);

    quint32 capturedKey() const { return m_key; }
    void setCapturedKey(quint32 vk);

signals:
    void keyCaptured(quint32 vk);
    // Emitted when the user presses a modifier key, so the dialog can clear the
    // matching modifier checkbox instead of requiring "Ctrl + Ctrl".
    void modifierCaptured(quint32 modBit);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void refreshLabel();

    quint32 m_key = 0;
    bool    m_capturing = false;
};

// ---------------------------------------------------------------------------

class RuleEditDialog : public QDialog {
    Q_OBJECT

public:
    explicit RuleEditDialog(const MappingRule &rule, QWidget *parent = nullptr);

    MappingRule rule() const;

protected:
    // Validates before closing, so an unusable rule can never reach the engine.
    void accept() override;

private:
    void buildUi();
    void loadRule(const MappingRule &rule);
    void collectRule();
    void onTriggerKindChanged();
    void onActionKindChanged();
    void updatePreview();

    MappingRule m_rule;

    QLabel      *m_previewTrigger = nullptr;
    QLabel      *m_previewAction  = nullptr;

    QLineEdit   *m_name = nullptr;
    QCheckBox   *m_enabled = nullptr;
    QCheckBox   *m_swallow = nullptr;

    QComboBox   *m_triggerKind = nullptr;
    QStackedWidget *m_triggerStack = nullptr;
    KeyCaptureButton *m_triggerKey = nullptr;
    QComboBox   *m_triggerButton = nullptr;
    QComboBox   *m_triggerWheel = nullptr;

    QCheckBox   *m_modCtrl = nullptr;
    QCheckBox   *m_modAlt = nullptr;
    QCheckBox   *m_modShift = nullptr;
    QCheckBox   *m_modWin = nullptr;

    QComboBox   *m_actionKind = nullptr;
    QStackedWidget *m_actionStack = nullptr;
    QComboBox   *m_actionKey = nullptr;
    QCheckBox   *m_actCtrl = nullptr;
    QCheckBox   *m_actAlt = nullptr;
    QCheckBox   *m_actShift = nullptr;
    QCheckBox   *m_actWin = nullptr;
    QComboBox   *m_clickButton = nullptr;
    QSpinBox    *m_clickCount = nullptr;
    QSpinBox    *m_moveDx = nullptr;
    QSpinBox    *m_moveDy = nullptr;
    QComboBox   *m_scrollDir = nullptr;
    QSpinBox    *m_scrollAmount = nullptr;
};

// ---------------------------------------------------------------------------

class MappingDialog : public QDialog {
    Q_OBJECT

public:
    explicit MappingDialog(MappingEngine *engine, QWidget *parent = nullptr);

    // Rules as edited.  Only meaningful when exec() returned Accepted.
    QList<MappingRule> rules() const { return m_rules; }

private:
    void buildUi();
    void reloadTable();
    void updateActionStates();
    void toggleRuleAt(int row);
    void addRule();
    void editRule();
    void removeRule();
    void moveRule(int delta);
    int  currentRow() const;

    MappingEngine     *m_engine = nullptr;
    QList<MappingRule> m_rules;

    QLabel       *m_statusBadge  = nullptr;
    QTableWidget *m_table        = nullptr;
    QPushButton  *m_editButton   = nullptr;
    QPushButton  *m_removeButton = nullptr;
    QPushButton  *m_upButton     = nullptr;
    QPushButton  *m_downButton   = nullptr;
};

} // namespace pet
