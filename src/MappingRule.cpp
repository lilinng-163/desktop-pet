#include "MappingRule.h"

#include <QCoreApplication>
#include <QJsonValue>
#include <QHash>

namespace pet {

namespace {

// Canonical key table.  Only ASCII names, so a config written on a Chinese
// Windows and one written on an English Windows describe the same key.
const QVector<NamedKey> kKeys = {
    {0x08, "Backspace"},   {0x09, "Tab"},         {0x0D, "Enter"},
    {0x10, "Shift"},       {0x11, "Ctrl"},        {0x12, "Alt"},
    {0x13, "Pause"},       {0x14, "CapsLock"},    {0x1B, "Esc"},
    {0x20, "Space"},       {0x21, "PageUp"},      {0x22, "PageDown"},
    {0x23, "End"},         {0x24, "Home"},        {0x25, "Left"},
    {0x26, "Up"},          {0x27, "Right"},       {0x28, "Down"},
    {0x2C, "PrintScreen"}, {0x2D, "Insert"},      {0x2E, "Delete"},
    {0x5B, "LeftWin"},     {0x5C, "RightWin"},    {0x5D, "Menu"},
    {0x60, "Num0"},        {0x61, "Num1"},        {0x62, "Num2"},
    {0x63, "Num3"},        {0x64, "Num4"},        {0x65, "Num5"},
    {0x66, "Num6"},        {0x67, "Num7"},        {0x68, "Num8"},
    {0x69, "Num9"},        {0x6A, "Num*"},        {0x6B, "Num+"},
    {0x6D, "Num-"},        {0x6E, "Num."},        {0x6F, "Num/"},
    {0x90, "NumLock"},     {0x91, "ScrollLock"},
    {0xA0, "LeftShift"},   {0xA1, "RightShift"},
    {0xA2, "LeftCtrl"},    {0xA3, "RightCtrl"},
    {0xA4, "LeftAlt"},     {0xA5, "RightAlt"},
    {0xBA, ";"},           {0xBB, "="},           {0xBC, ","},
    {0xBD, "-"},           {0xBE, "."},           {0xBF, "/"},
    {0xC0, "`"},           {0xDB, "["},           {0xDC, "\\"},
    {0xDD, "]"},           {0xDE, "'"},
};

QVector<NamedKey> buildKeyTable()
{
    QVector<NamedKey> all;
    all.reserve(kKeys.size() + 26 + 10 + 24);
    all.append(kKeys);

    // A..Z
    for (quint32 i = 0; i < 26; ++i)
        all.append({0x41 + i, nullptr});
    // 0..9
    for (quint32 i = 0; i < 10; ++i)
        all.append({0x30 + i, nullptr});
    // F1..F24
    for (quint32 i = 0; i < 24; ++i)
        all.append({0x70 + i, nullptr});
    return all;
}

// Static storage for the generated A-Z / 0-9 / F-keys names, since NamedKey
// holds a raw pointer.
const QVector<QByteArray> &generatedNames()
{
    static const QVector<QByteArray> names = [] {
        QVector<QByteArray> n;
        for (int i = 0; i < 26; ++i)
            n.append(QByteArray(1, char('A' + i)));
        for (int i = 0; i < 10; ++i)
            n.append(QByteArray::number(i));
        for (int i = 1; i <= 24; ++i)
            n.append("F" + QByteArray::number(i));
        return n;
    }();
    return names;
}

const QVector<NamedKey> &keyTable()
{
    static const QVector<NamedKey> table = [] {
        QVector<NamedKey> t = buildKeyTable();
        const QVector<QByteArray> &names = generatedNames();
        // The generated entries were appended in the same order after kKeys,
        // so patch their name pointers in.
        const int base = t.size() - names.size();
        for (int i = 0; i < names.size(); ++i)
            t[base + i].name = names.at(i).constData();
        return t;
    }();
    return table;
}

const QHash<quint32, QString> &vkToNameMap()
{
    static const QHash<quint32, QString> map = [] {
        QHash<quint32, QString> m;
        for (const NamedKey &k : keyTable())
            m.insert(k.vk, QString::fromLatin1(k.name));
        return m;
    }();
    return map;
}

} // namespace

const QVector<NamedKey> &namedKeys()
{
    return keyTable();
}

QString mouseButtonName(int btn)
{
    switch (btn) {
    case MBtnLeft:   return QStringLiteral("鼠标左键");
    case MBtnRight:  return QStringLiteral("鼠标右键");
    case MBtnMiddle: return QStringLiteral("鼠标中键");
    case MBtnX1:     return QStringLiteral("鼠标侧键1");
    case MBtnX2:     return QStringLiteral("鼠标侧键2");
    default:         return QStringLiteral("鼠标?");
    }
}

QString vkName(quint32 vk)
{
    if (vk == 0)
        return QStringLiteral("(未设置)");
    const auto it = vkToNameMap().constFind(vk);
    if (it != vkToNameMap().constEnd())
        return it.value();
    return QStringLiteral("VK_0x%1").arg(vk, 2, 16, QLatin1Char('0')).toUpper();
}

quint32 vkFromName(const QString &name, bool *ok)
{
    const auto &map = vkToNameMap();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        if (it.value().compare(name, Qt::CaseInsensitive) == 0) {
            if (ok)
                *ok = true;
            return it.key();
        }
    }
    if (ok)
        *ok = false;
    return 0;
}

QString modifierNames(quint32 mods)
{
    QStringList parts;
    if (mods & ModControl)
        parts << QStringLiteral("Ctrl");
    if (mods & ModAlt)
        parts << QStringLiteral("Alt");
    if (mods & ModShift)
        parts << QStringLiteral("Shift");
    if (mods & ModWin)
        parts << QStringLiteral("Win");
    return parts.join(QLatin1Char('+'));
}

QString describeTrigger(const MappingRule &rule)
{
    const QString prefix = modifierNames(rule.mods);
    QString base;
    switch (rule.trigger) {
    case TriggerKind::Key:
        base = vkName(rule.triggerVk);
        break;
    case TriggerKind::MouseButton:
        base = mouseButtonName(rule.triggerBtn);
        break;
    case TriggerKind::Wheel:
        base = rule.wheelDir > 0 ? QStringLiteral("滚轮向上") : QStringLiteral("滚轮向下");
        break;
    }
    return prefix.isEmpty() ? base : prefix + QLatin1Char('+') + base;
}

QString describeAction(const MappingRule &rule)
{
    switch (rule.action) {
    case ActionKind::KeyChord: {
        const QString prefix = modifierNames(rule.actionMods);
        const QString base = vkName(rule.actionVk);
        return prefix.isEmpty() ? base : prefix + QLatin1Char('+') + base;
    }
    case ActionKind::MouseClick: {
        const QString btn = mouseButtonName(rule.clickBtn);
        return rule.clickCount > 1
                   ? QStringLiteral("%1 × %2").arg(btn).arg(rule.clickCount)
                   : btn + QStringLiteral("单击");
    }
    case ActionKind::MouseMove:
        return QStringLiteral("移动 (%1, %2)").arg(rule.moveDx).arg(rule.moveDy);
    case ActionKind::MouseScroll:
        return QStringLiteral("滚轮%1 %2 格")
            .arg(rule.scrollAmount >= 0 ? QStringLiteral("上") : QStringLiteral("下"))
            .arg(qAbs(rule.scrollAmount));
    }
    return QStringLiteral("?");
}

// ---------------------------------------------------------------------------
// Serialisation
// ---------------------------------------------------------------------------

QJsonObject MappingRule::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("name"), name);
    o.insert(QStringLiteral("enabled"), enabled);

    o.insert(QStringLiteral("trigger"), int(trigger));
    o.insert(QStringLiteral("triggerVk"), double(triggerVk));
    o.insert(QStringLiteral("triggerBtn"), triggerBtn);
    o.insert(QStringLiteral("wheelDir"), wheelDir);
    o.insert(QStringLiteral("mods"), double(mods));
    o.insert(QStringLiteral("swallow"), swallow);

    o.insert(QStringLiteral("action"), int(action));
    o.insert(QStringLiteral("actionVk"), double(actionVk));
    o.insert(QStringLiteral("actionMods"), double(actionMods));
    o.insert(QStringLiteral("clickBtn"), clickBtn);
    o.insert(QStringLiteral("clickCount"), clickCount);
    o.insert(QStringLiteral("moveDx"), moveDx);
    o.insert(QStringLiteral("moveDy"), moveDy);
    o.insert(QStringLiteral("scrollAmount"), scrollAmount);
    return o;
}

MappingRule MappingRule::fromJson(const QJsonObject &obj)
{
    MappingRule r;
    r.name    = obj.value(QStringLiteral("name")).toString();
    r.enabled = obj.value(QStringLiteral("enabled")).toBool(true);

    r.trigger    = TriggerKind(obj.value(QStringLiteral("trigger")).toInt(int(TriggerKind::Key)));
    r.triggerVk  = quint32(obj.value(QStringLiteral("triggerVk")).toDouble());
    r.triggerBtn = obj.value(QStringLiteral("triggerBtn")).toInt(MBtnMiddle);
    r.wheelDir   = obj.value(QStringLiteral("wheelDir")).toInt(1);
    r.mods       = quint32(obj.value(QStringLiteral("mods")).toDouble());
    r.swallow    = obj.value(QStringLiteral("swallow")).toBool(true);

    r.action       = ActionKind(obj.value(QStringLiteral("action")).toInt(int(ActionKind::KeyChord)));
    r.actionVk     = quint32(obj.value(QStringLiteral("actionVk")).toDouble());
    r.actionMods   = quint32(obj.value(QStringLiteral("actionMods")).toDouble());
    r.clickBtn     = obj.value(QStringLiteral("clickBtn")).toInt(MBtnLeft);
    r.clickCount   = obj.value(QStringLiteral("clickCount")).toInt(1);
    r.moveDx       = obj.value(QStringLiteral("moveDx")).toInt(0);
    r.moveDy       = obj.value(QStringLiteral("moveDy")).toInt(0);
    r.scrollAmount = obj.value(QStringLiteral("scrollAmount")).toInt(1);

    // Clamp values that would otherwise reach SendInput out of range.
    if (r.clickCount < 1)
        r.clickCount = 1;
    if (r.clickCount > 20)
        r.clickCount = 20;
    if (r.scrollAmount == 0)
        r.scrollAmount = 1;
    r.wheelDir = r.wheelDir >= 0 ? 1 : -1;
    return r;
}

QList<MappingRule> defaultRules()
{
    QList<MappingRule> rules;

    // 1. CapsLock -> Esc.  The classic remap, and a good smoke test that the
    //    hook is actually installed and suppressing.
    {
        MappingRule r;
        r.name      = QStringLiteral("CapsLock → Esc");
        r.trigger   = TriggerKind::Key;
        r.triggerVk = 0x14; // VK_CAPITAL
        r.action    = ActionKind::KeyChord;
        r.actionVk  = 0x1B; // VK_ESCAPE
        r.swallow   = true;
        rules << r;
    }

    // 2. Middle mouse button -> double left click.  Pure mouse mapping.
    {
        MappingRule r;
        r.name       = QStringLiteral("鼠标中键 → 双击左键");
        r.trigger    = TriggerKind::MouseButton;
        r.triggerBtn = MBtnMiddle;
        r.action     = ActionKind::MouseClick;
        r.clickBtn   = MBtnLeft;
        r.clickCount = 2;
        r.swallow    = true;
        rules << r;
    }

    // 3. Side button 1 -> Ctrl+C.
    {
        MappingRule r;
        r.name       = QStringLiteral("鼠标侧键1 → Ctrl+C");
        r.trigger    = TriggerKind::MouseButton;
        r.triggerBtn = MBtnX1;
        r.action     = ActionKind::KeyChord;
        r.actionMods = ModControl;
        r.actionVk   = 0x43; // 'C'
        r.swallow    = true;
        rules << r;
    }

    // 4. Side button 2 -> Ctrl+V.
    {
        MappingRule r;
        r.name       = QStringLiteral("鼠标侧键2 → Ctrl+V");
        r.trigger    = TriggerKind::MouseButton;
        r.triggerBtn = MBtnX2;
        r.action     = ActionKind::KeyChord;
        r.actionMods = ModControl;
        r.actionVk   = 0x56; // 'V'
        r.swallow    = true;
        rules << r;
    }

    // 5. Ctrl + wheel -> scroll faster (returns the wheel to native apps, so
    //    the rule is non-swallowing and simply adds extra notches).
    {
        MappingRule r;
        r.name          = QStringLiteral("滚轮 → 加速滚动");
        r.enabled       = false; // off by default: it is an opinionated tweak
        r.trigger       = TriggerKind::Wheel;
        r.wheelDir      = 1;
        r.mods          = ModControl;
        r.action        = ActionKind::MouseScroll;
        r.scrollAmount  = 3;
        r.swallow       = true;
        rules << r;
    }

    return rules;
}

} // namespace pet
