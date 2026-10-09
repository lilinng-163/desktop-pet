#include "MappingDialog.h"

#include "MappingEngine.h"
#include "Win32Header.h" // VK_* constants; after the Qt / project headers

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace pet {

namespace {

// Modifier bit -> the virtual key that "is" it.  Used to detect a modifier
// press during key capture.
quint32 modBitForKey(quint32 vk)
{
    switch (vk) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
        return ModControl;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
        return ModAlt;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
        return ModShift;
    case VK_LWIN:
    case VK_RWIN:
        return ModWin;
    default:
        return 0;
    }
}

struct MouseChoice {
    int         button;
    const char *label;
};

const MouseChoice kMouseChoices[] = {
    {MBtnLeft,   "左键"},
    {MBtnRight,  "右键"},
    {MBtnMiddle, "中键"},
    {MBtnX1,     "侧键1"},
    {MBtnX2,     "侧键2"},
};

quint32 modifierBits(bool ctrl, bool alt, bool shift, bool win)
{
    quint32 bits = ModNone;
    if (ctrl)
        bits |= ModControl;
    if (alt)
        bits |= ModAlt;
    if (shift)
        bits |= ModShift;
    if (win)
        bits |= ModWin;
    return bits;
}

void makePrimaryButton(QPushButton *button)
{
    if (!button)
        return;
    button->setObjectName(QStringLiteral("primaryButton"));
    // QDialogButtonBox may polish its role buttons before their object names
    // are assigned.  Keep the role styling local so it is deterministic both
    // in the live dialog and in --render-settings snapshots.
    button->setStyleSheet(QStringLiteral(
        "QPushButton { min-height:24px; padding:5px 13px; color:#FFFFFF;"
        " background:#4C79B5; border:1px solid #4C79B5; border-radius:7px;"
        " font-weight:600; }"
        "QPushButton:hover { background:#3E6BA6; border-color:#3E6BA6; }"
        "QPushButton:pressed { background:#315C91; }"
        "QPushButton:focus { border:2px solid #24384C; padding:4px 12px; }"));
}

} // namespace

// ---------------------------------------------------------------------------
// KeyCaptureButton
// ---------------------------------------------------------------------------

KeyCaptureButton::KeyCaptureButton(QWidget *parent)
    : QPushButton(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMinimumWidth(170);
    refreshLabel();
    connect(this, &QPushButton::clicked, this, [this] {
        m_capturing = true;
        setText(QStringLiteral("请按下按键…"));
        setFocus(Qt::OtherFocusReason);
    });
}

void KeyCaptureButton::setCapturedKey(quint32 vk)
{
    m_key = vk;
    m_capturing = false;
    refreshLabel();
}

void KeyCaptureButton::refreshLabel()
{
    setText(m_key == 0 ? QStringLiteral("点击后按下键盘按键…")
                       : QStringLiteral("触发键：%1").arg(vkName(m_key)));
}

void KeyCaptureButton::keyPressEvent(QKeyEvent *event)
{
    if (!m_capturing) {
        QPushButton::keyPressEvent(event);
        return;
    }

    // Qt reports the platform virtual key directly on Windows, which is exactly
    // the value the low-level hook will deliver.
    const quint32 vk = quint32(event->nativeVirtualKey());

    if (event->key() == Qt::Key_Escape && vk == VK_ESCAPE) {
        m_capturing = false;
        refreshLabel();
        event->accept();
        return;
    }

    if (vk == 0) {
        event->accept();
        return;
    }

    m_capturing = false;

    const quint32 bit = modBitForKey(vk);
    if (bit != 0) {
        // The captured key *is* a modifier: report it so the dialog can drop
        // the now-redundant checkbox instead of demanding "Ctrl + Ctrl".
        setCapturedKey(vk);
        emit modifierCaptured(bit);
    } else {
        setCapturedKey(vk);
    }
    emit keyCaptured(vk);
    event->accept();
}

void KeyCaptureButton::mousePressEvent(QMouseEvent *event)
{
    if (m_capturing) {
        // A click while waiting means "cancel the capture".
        m_capturing = false;
        refreshLabel();
    }
    QPushButton::mousePressEvent(event);
}

void KeyCaptureButton::focusOutEvent(QFocusEvent *event)
{
    if (m_capturing) {
        m_capturing = false;
        refreshLabel();
    }
    QPushButton::focusOutEvent(event);
}

// ---------------------------------------------------------------------------
// RuleEditDialog
// ---------------------------------------------------------------------------

RuleEditDialog::RuleEditDialog(const MappingRule &rule, QWidget *parent)
    : QDialog(parent)
    , m_rule(rule)
{
    buildUi();
    loadRule(rule);
}

void RuleEditDialog::buildUi()
{
    setWindowTitle(m_rule.name.isEmpty() ? QStringLiteral("添加映射规则")
                                         : QStringLiteral("编辑映射规则"));
    setMinimumWidth(500);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    // --- identity ---------------------------------------------------------
    auto *identity = new QFormLayout;
    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(QStringLiteral("例如：CapsLock → Esc"));
    identity->addRow(QStringLiteral("规则名称"), m_name);

    m_enabled = new QCheckBox(QStringLiteral("启用这条规则"), this);
    identity->addRow(QString(), m_enabled);
    root->addLayout(identity);

    // --- trigger ----------------------------------------------------------
    auto *triggerBox = new QGroupBox(QStringLiteral("触发（你按下什么）"), this);
    auto *triggerLayout = new QVBoxLayout(triggerBox);

    m_triggerKind = new QComboBox(triggerBox);
    m_triggerKind->addItem(QStringLiteral("键盘按键"), int(TriggerKind::Key));
    m_triggerKind->addItem(QStringLiteral("鼠标按键"), int(TriggerKind::MouseButton));
    m_triggerKind->addItem(QStringLiteral("鼠标滚轮"), int(TriggerKind::Wheel));
    triggerLayout->addWidget(m_triggerKind);

    m_triggerStack = new QStackedWidget(triggerBox);
    m_triggerStack->addWidget(new QLabel(QStringLiteral("按下面的按钮，然后按下你要映射的键。"), triggerBox));

    auto *mousePage = new QWidget(triggerBox);
    auto *mouseLayout = new QHBoxLayout(mousePage);
    mouseLayout->setContentsMargins(0, 0, 0, 0);
    m_triggerButton = new QComboBox(mousePage);
    for (const MouseChoice &choice : kMouseChoices)
        m_triggerButton->addItem(QString::fromUtf8(choice.label), choice.button);
    mouseLayout->addWidget(m_triggerButton);
    mouseLayout->addStretch();
    m_triggerStack->addWidget(mousePage);

    auto *wheelPage = new QWidget(triggerBox);
    auto *wheelLayout = new QHBoxLayout(wheelPage);
    wheelLayout->setContentsMargins(0, 0, 0, 0);
    m_triggerWheel = new QComboBox(wheelPage);
    m_triggerWheel->addItem(QStringLiteral("向上滚动"), 1);
    m_triggerWheel->addItem(QStringLiteral("向下滚动"), -1);
    wheelLayout->addWidget(m_triggerWheel);
    wheelLayout->addStretch();
    m_triggerStack->addWidget(wheelPage);

    triggerLayout->addWidget(m_triggerStack);

    m_triggerKey = new KeyCaptureButton(triggerBox);
    m_triggerKey->setObjectName(QStringLiteral("captureButton"));
    triggerLayout->addWidget(m_triggerKey, 0, Qt::AlignLeft);

    auto *modRow = new QHBoxLayout;
    modRow->addWidget(new QLabel(QStringLiteral("同时按住："), triggerBox));
    m_modCtrl = new QCheckBox(QStringLiteral("Ctrl"), triggerBox);
    m_modAlt = new QCheckBox(QStringLiteral("Alt"), triggerBox);
    m_modShift = new QCheckBox(QStringLiteral("Shift"), triggerBox);
    m_modWin = new QCheckBox(QStringLiteral("Win"), triggerBox);
    modRow->addWidget(m_modCtrl);
    modRow->addWidget(m_modAlt);
    modRow->addWidget(m_modShift);
    modRow->addWidget(m_modWin);
    modRow->addStretch();
    triggerLayout->addLayout(modRow);

    root->addWidget(triggerBox);

    // --- action -----------------------------------------------------------
    auto *actionBox = new QGroupBox(QStringLiteral("动作（宠物替你做什么）"), this);
    auto *actionLayout = new QVBoxLayout(actionBox);

    m_actionKind = new QComboBox(actionBox);
    m_actionKind->addItem(QStringLiteral("发送按键"), int(ActionKind::KeyChord));
    m_actionKind->addItem(QStringLiteral("鼠标点击"), int(ActionKind::MouseClick));
    m_actionKind->addItem(QStringLiteral("鼠标移动"), int(ActionKind::MouseMove));
    m_actionKind->addItem(QStringLiteral("鼠标滚轮"), int(ActionKind::MouseScroll));
    actionLayout->addWidget(m_actionKind);

    m_actionStack = new QStackedWidget(actionBox);

    // page 0: key chord
    auto *keyPage = new QWidget(actionBox);
    auto *keyLayout = new QVBoxLayout(keyPage);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(new QLabel(QStringLiteral("按键："), keyPage));
    m_actionKey = new QComboBox(keyPage);
    for (const NamedKey &key : namedKeys())
        m_actionKey->addItem(QString::fromLatin1(key.name), key.vk);
    keyRow->addWidget(m_actionKey, 1);
    keyLayout->addLayout(keyRow);

    auto *actModRow = new QHBoxLayout;
    actModRow->addWidget(new QLabel(QStringLiteral("同时按下："), keyPage));
    m_actCtrl = new QCheckBox(QStringLiteral("Ctrl"), keyPage);
    m_actAlt = new QCheckBox(QStringLiteral("Alt"), keyPage);
    m_actShift = new QCheckBox(QStringLiteral("Shift"), keyPage);
    m_actWin = new QCheckBox(QStringLiteral("Win"), keyPage);
    actModRow->addWidget(m_actCtrl);
    actModRow->addWidget(m_actAlt);
    actModRow->addWidget(m_actShift);
    actModRow->addWidget(m_actWin);
    actModRow->addStretch();
    keyLayout->addLayout(actModRow);
    m_actionStack->addWidget(keyPage);

    // page 1: mouse click
    auto *clickPage = new QWidget(actionBox);
    auto *clickLayout = new QHBoxLayout(clickPage);
    clickLayout->setContentsMargins(0, 0, 0, 0);
    m_clickButton = new QComboBox(clickPage);
    for (const MouseChoice &choice : kMouseChoices)
        m_clickButton->addItem(QString::fromUtf8(choice.label), choice.button);
    clickLayout->addWidget(m_clickButton);
    clickLayout->addWidget(new QLabel(QStringLiteral("点击次数："), clickPage));
    m_clickCount = new QSpinBox(clickPage);
    m_clickCount->setRange(1, 20);
    clickLayout->addWidget(m_clickCount);
    clickLayout->addStretch();
    m_actionStack->addWidget(clickPage);

    // page 2: mouse move
    auto *movePage = new QWidget(actionBox);
    auto *moveLayout = new QHBoxLayout(movePage);
    moveLayout->setContentsMargins(0, 0, 0, 0);
    moveLayout->addWidget(new QLabel(QStringLiteral("水平位移 X："), movePage));
    m_moveDx = new QSpinBox(movePage);
    m_moveDx->setRange(-2000, 2000);
    moveLayout->addWidget(m_moveDx);
    moveLayout->addWidget(new QLabel(QStringLiteral("垂直位移 Y："), movePage));
    m_moveDy = new QSpinBox(movePage);
    m_moveDy->setRange(-2000, 2000);
    moveLayout->addWidget(m_moveDy);
    moveLayout->addStretch();
    m_actionStack->addWidget(movePage);

    // page 3: wheel
    auto *scrollPage = new QWidget(actionBox);
    auto *scrollLayout = new QHBoxLayout(scrollPage);
    scrollLayout->setContentsMargins(0, 0, 0, 0);
    m_scrollDir = new QComboBox(scrollPage);
    m_scrollDir->addItem(QStringLiteral("向上"), 1);
    m_scrollDir->addItem(QStringLiteral("向下"), -1);
    scrollLayout->addWidget(m_scrollDir);
    scrollLayout->addWidget(new QLabel(QStringLiteral("格数："), scrollPage));
    m_scrollAmount = new QSpinBox(scrollPage);
    m_scrollAmount->setRange(1, 50);
    scrollLayout->addWidget(m_scrollAmount);
    scrollLayout->addStretch();
    m_actionStack->addWidget(scrollPage);

    actionLayout->addWidget(m_actionStack);
    root->addWidget(actionBox);

    // --- behaviour --------------------------------------------------------
    m_swallow = new QCheckBox(QStringLiteral("拦截原始事件（上层程序收不到你按下的那个键）"), this);
    m_swallow->setObjectName(QStringLiteral("warningCheck"));
    root->addWidget(m_swallow);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("确定"));
    makePrimaryButton(buttons->button(QDialogButtonBox::Ok));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    root->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_triggerKind, &QComboBox::currentIndexChanged,
            this, &RuleEditDialog::onTriggerKindChanged);
    connect(m_actionKind, &QComboBox::currentIndexChanged,
            this, &RuleEditDialog::onActionKindChanged);
    connect(m_triggerKey, &KeyCaptureButton::modifierCaptured, this, [this](quint32 bit) {
        // The trigger *is* the modifier, so drop the redundant requirement.
        if (bit == ModControl)
            m_modCtrl->setChecked(false);
        else if (bit == ModAlt)
            m_modAlt->setChecked(false);
        else if (bit == ModShift)
            m_modShift->setChecked(false);
        else if (bit == ModWin)
            m_modWin->setChecked(false);
    });
    connect(m_triggerKey, &KeyCaptureButton::keyCaptured, this, [this](quint32 vk) {
        if (m_name->text().trimmed().isEmpty()) {
            m_name->setText(QStringLiteral("%1 → …").arg(vkName(vk)));
            m_name->setCursorPosition(0);
        }
        onTriggerKindChanged();
    });

    onTriggerKindChanged();
    onActionKindChanged();
}

void RuleEditDialog::loadRule(const MappingRule &rule)
{
    m_rule = rule;

    m_name->setText(rule.name);
    m_enabled->setChecked(rule.enabled);
    m_swallow->setChecked(rule.swallow);

    m_triggerKind->setCurrentIndex(m_triggerKind->findData(int(rule.trigger)));
    m_triggerKey->setCapturedKey(rule.triggerVk);

    const int btnIndex = m_triggerButton->findData(rule.triggerBtn);
    m_triggerButton->setCurrentIndex(btnIndex < 0 ? 0 : btnIndex);

    m_triggerWheel->setCurrentIndex(rule.wheelDir >= 0 ? 0 : 1);

    m_modCtrl->setChecked(rule.mods & ModControl);
    m_modAlt->setChecked(rule.mods & ModAlt);
    m_modShift->setChecked(rule.mods & ModShift);
    m_modWin->setChecked(rule.mods & ModWin);

    m_actionKind->setCurrentIndex(m_actionKind->findData(int(rule.action)));

    const int actionKeyIndex = m_actionKey->findData(rule.actionVk);
    if (actionKeyIndex >= 0)
        m_actionKey->setCurrentIndex(actionKeyIndex);

    m_actCtrl->setChecked(rule.actionMods & ModControl);
    m_actAlt->setChecked(rule.actionMods & ModAlt);
    m_actShift->setChecked(rule.actionMods & ModShift);
    m_actWin->setChecked(rule.actionMods & ModWin);

    const int clickIndex = m_clickButton->findData(rule.clickBtn);
    m_clickButton->setCurrentIndex(clickIndex < 0 ? 0 : clickIndex);
    m_clickCount->setValue(rule.clickCount);

    m_moveDx->setValue(rule.moveDx);
    m_moveDy->setValue(rule.moveDy);

    m_scrollDir->setCurrentIndex(rule.scrollAmount >= 0 ? 0 : 1);
    m_scrollAmount->setValue(qMax(1, qAbs(rule.scrollAmount)));

    onTriggerKindChanged();
    onActionKindChanged();
}

void RuleEditDialog::onTriggerKindChanged()
{
    const auto kind = TriggerKind(m_triggerKind->currentData().toInt());
    switch (kind) {
    case TriggerKind::Key:
        m_triggerStack->setCurrentIndex(0);
        m_triggerKey->setVisible(true);
        break;
    case TriggerKind::MouseButton:
        m_triggerStack->setCurrentIndex(1);
        m_triggerKey->setVisible(false);
        break;
    case TriggerKind::Wheel:
        m_triggerStack->setCurrentIndex(2);
        m_triggerKey->setVisible(false);
        break;
    }
}

void RuleEditDialog::onActionKindChanged()
{
    const auto kind = ActionKind(m_actionKind->currentData().toInt());
    switch (kind) {
    case ActionKind::KeyChord:   m_actionStack->setCurrentIndex(0); break;
    case ActionKind::MouseClick: m_actionStack->setCurrentIndex(1); break;
    case ActionKind::MouseMove:  m_actionStack->setCurrentIndex(2); break;
    case ActionKind::MouseScroll:m_actionStack->setCurrentIndex(3); break;
    }
}

void RuleEditDialog::collectRule()
{
    MappingRule r;
    r.name    = m_name->text().trimmed();
    r.enabled = m_enabled->isChecked();
    r.swallow = m_swallow->isChecked();

    r.trigger = TriggerKind(m_triggerKind->currentData().toInt());
    r.triggerVk  = m_triggerKey->capturedKey();
    r.triggerBtn = m_triggerButton->currentData().toInt();
    r.wheelDir   = m_triggerWheel->currentData().toInt();
    r.mods = modifierBits(m_modCtrl->isChecked(), m_modAlt->isChecked(),
                          m_modShift->isChecked(), m_modWin->isChecked());

    r.action = ActionKind(m_actionKind->currentData().toInt());
    r.actionVk = quint32(m_actionKey->currentData().toUInt());
    r.actionMods = modifierBits(m_actCtrl->isChecked(), m_actAlt->isChecked(),
                                m_actShift->isChecked(), m_actWin->isChecked());
    r.clickBtn   = m_clickButton->currentData().toInt();
    r.clickCount = m_clickCount->value();
    r.moveDx     = m_moveDx->value();
    r.moveDy     = m_moveDy->value();
    r.scrollAmount = m_scrollDir->currentData().toInt() * m_scrollAmount->value();

    if (r.name.isEmpty())
        r.name = QStringLiteral("%1 → %2").arg(describeTrigger(r), describeAction(r));

    m_rule = r;
}

MappingRule RuleEditDialog::rule() const
{
    return m_rule;
}

void RuleEditDialog::accept()
{
    collectRule();

    // Refuse rules that could never do anything, rather than silently ignoring
    // them at hook time.
    if (m_rule.trigger == TriggerKind::Key && m_rule.triggerVk == 0) {
        QMessageBox::warning(this, QStringLiteral("规则不完整"),
                             QStringLiteral("请先按下要映射的触发键。"));
        return;
    }
    if (m_rule.action == ActionKind::KeyChord && m_rule.actionVk == 0) {
        QMessageBox::warning(this, QStringLiteral("规则不完整"),
                             QStringLiteral("请选择要发送的按键。"));
        return;
    }
    if (m_rule.action == ActionKind::MouseMove && m_rule.moveDx == 0 && m_rule.moveDy == 0) {
        QMessageBox::warning(this, QStringLiteral("规则不完整"),
                             QStringLiteral("鼠标移动的位移不能同时为 0。"));
        return;
    }

    QDialog::accept();
}

// ---------------------------------------------------------------------------
// MappingDialog
// ---------------------------------------------------------------------------

MappingDialog::MappingDialog(MappingEngine *engine, QWidget *parent)
    : QDialog(parent)
    , m_engine(engine)
{
    m_rules = engine ? engine->rules() : defaultRules();
    buildUi();
    reloadTable();
}

void MappingDialog::buildUi()
{
    setWindowTitle(QStringLiteral("按键 / 鼠标映射规则"));
    resize(760, 500);
    setMinimumSize(680, 440);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    auto *hint = new QLabel(
        QStringLiteral("规则从上到下匹配，命中第一条后停止。只有主菜单启用改键时，规则才会全局生效。"),
        this);
    hint->setWordWrap(true);
    hint->setObjectName(QStringLiteral("dialogLead"));
    root->addWidget(hint);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels({QStringLiteral("启用"), QStringLiteral("名称"),
                                        QStringLiteral("触发"), QStringLiteral("动作")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setFocusPolicy(Qt::StrongFocus);
    m_table->verticalHeader()->setDefaultSectionSize(39);
    root->addWidget(m_table);

    auto *buttons = new QHBoxLayout;
    auto *addButton = new QPushButton(QStringLiteral("添加…"), this);
    m_editButton = new QPushButton(QStringLiteral("编辑…"), this);
    m_removeButton = new QPushButton(QStringLiteral("删除"), this);
    m_removeButton->setObjectName(QStringLiteral("dangerButton"));
    auto *upButton = new QPushButton(QStringLiteral("上移"), this);
    auto *downButton = new QPushButton(QStringLiteral("下移"), this);

    buttons->addWidget(addButton);
    buttons->addWidget(m_editButton);
    buttons->addWidget(m_removeButton);
    buttons->addSpacing(12);
    buttons->addWidget(upButton);
    buttons->addWidget(downButton);
    buttons->addStretch();
    root->addLayout(buttons);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    box->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    makePrimaryButton(box->button(QDialogButtonBox::Ok));
    box->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    root->addWidget(box);

    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(addButton, &QPushButton::clicked, this, &MappingDialog::addRule);
    connect(m_editButton, &QPushButton::clicked, this, &MappingDialog::editRule);
    connect(m_removeButton, &QPushButton::clicked, this, &MappingDialog::removeRule);
    connect(upButton, &QPushButton::clicked, this, [this] { moveRule(-1); });
    connect(downButton, &QPushButton::clicked, this, [this] { moveRule(1); });
    connect(m_table, &QTableWidget::doubleClicked, this, &MappingDialog::editRule);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool has = currentRow() >= 0;
        m_editButton->setEnabled(has);
        m_removeButton->setEnabled(has);
    });

    m_editButton->setEnabled(false);
    m_removeButton->setEnabled(false);
}

void MappingDialog::reloadTable()
{
    m_table->setRowCount(m_rules.size());
    for (int row = 0; row < m_rules.size(); ++row) {
        const MappingRule &rule = m_rules.at(row);

        auto *enabled = new QTableWidgetItem(rule.enabled ? QStringLiteral("✔") : QStringLiteral("—"));
        enabled->setTextAlignment(Qt::AlignCenter);
        if (!rule.enabled) {
            enabled->setForeground(QColor(0xAA, 0xAA, 0xAA));
        }
        m_table->setItem(row, 0, enabled);

        auto *name = new QTableWidgetItem(rule.name);
        if (!rule.enabled)
            name->setForeground(QColor(0xAA, 0xAA, 0xAA));
        m_table->setItem(row, 1, name);

        auto *trigger = new QTableWidgetItem(describeTrigger(rule));
        auto *action = new QTableWidgetItem(describeAction(rule));
        if (!rule.enabled) {
            trigger->setForeground(QColor(0x93, 0xA2, 0xB2));
            action->setForeground(QColor(0x93, 0xA2, 0xB2));
        }
        m_table->setItem(row, 2, trigger);
        m_table->setItem(row, 3, action);
    }
}

int MappingDialog::currentRow() const
{
    const auto selected = m_table->selectionModel()->selectedRows();
    return selected.isEmpty() ? -1 : selected.first().row();
}

void MappingDialog::addRule()
{
    MappingRule fresh;
    fresh.name = QString();
    fresh.action = ActionKind::KeyChord;

    RuleEditDialog dialog(fresh, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_rules.append(dialog.rule());
    reloadTable();
    m_table->selectRow(m_rules.size() - 1);
}

void MappingDialog::editRule()
{
    const int row = currentRow();
    if (row < 0 || row >= m_rules.size())
        return;

    RuleEditDialog dialog(m_rules.at(row), this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_rules[row] = dialog.rule();
    reloadTable();
    m_table->selectRow(row);
}

void MappingDialog::removeRule()
{
    const int row = currentRow();
    if (row < 0 || row >= m_rules.size())
        return;

    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除规则"),
        QStringLiteral("确定删除规则「%1」？").arg(m_rules.at(row).name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    m_rules.removeAt(row);
    reloadTable();
}

void MappingDialog::moveRule(int delta)
{
    const int row = currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= m_rules.size())
        return;

    m_rules.swapItemsAt(row, target);
    reloadTable();
    m_table->selectRow(target);
}

} // namespace pet
