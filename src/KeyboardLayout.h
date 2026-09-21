#pragma once

// ---------------------------------------------------------------------------
// Where each key sits on the drawn keyboard.
//
// Positions are in "key units": 1u is one letter key wide.  The alphabetic
// block is exactly 15u across (the ANSI standard), and the arrow cluster sits
// to its right, so the whole board is 18.5u.  The renderer multiplies by a
// pixel pitch, which keeps the layout resolution-independent.
// ---------------------------------------------------------------------------

#include <QString>
#include <QVector>
#include <QtGlobal>

namespace pet {

struct KeyCap {
    quint32     vk;         // 0 marks a purely decorative cap
    quint8      row;        // 0 = number row ... 4 = bottom row
    qreal       x;          // left edge, in key units from the block origin
    qreal       w;          // width, in key units
    const char *label;      // nullptr for letters/digits, which derive from vk
    const char *shiftLabel; // optional shifted legend, e.g. "!" over "1"
};

// The full board, in drawing order (back to front does not matter; they do not
// overlap).
const QVector<KeyCap> &keyCaps();

// Width of the alphabetic block, and of the whole board including the arrows.
constexpr qreal kAlnumBlockUnits = 15.0;
constexpr qreal kBoardUnits      = 18.5;
constexpr int   kRowCount        = 5;

// Legend to draw on a cap: the explicit label when there is one, otherwise the
// letter or digit the virtual key stands for.
QString keyLegend(const KeyCap &cap);

} // namespace pet
