#include "KeyboardLayout.h"

namespace pet {

namespace {

// ANSI 104-key layout, alphabetic block plus the arrow cluster.
//
// Every row of the alphabetic block is exactly 15u wide, which is what makes
// the staggered columns line up the way they do on a real board:
//   row 0   13 x 1u  + 2u Backspace            = 15
//   row 1   1.5u Tab + 12 x 1u + 1.5u backslash = 15
//   row 2   1.75u Caps + 11 x 1u + 2.25u Enter  = 15
//   row 3   2.25u LShift + 10 x 1u + 2.75u RShift = 15
//   row 4   1.25 + 1.25 + 1.25 + 6.25 Space + 1.25 + 1.25 + 1.25 + 1.25 = 15
//
// The arrow cluster starts at 15.5u, i.e. half a key of daylight after the
// block, and is inset one row down like a real inverted-T.
const QVector<KeyCap> kCaps = {
    // --- row 0: numbers -----------------------------------------------------
    {0x60, 0,  0.00, 1.0, "`",  "~"},
    {0x31, 0,  1.00, 1.0, "1",  "!"},
    {0x32, 0,  2.00, 1.0, "2",  "@"},
    {0x33, 0,  3.00, 1.0, "3",  "#"},
    {0x34, 0,  4.00, 1.0, "4",  "$"},
    {0x35, 0,  5.00, 1.0, "5",  "%"},
    {0x36, 0,  6.00, 1.0, "6",  "^"},
    {0x37, 0,  7.00, 1.0, "7",  "&"},
    {0x38, 0,  8.00, 1.0, "8",  "*"},
    {0x39, 0,  9.00, 1.0, "9",  "("},
    {0x30, 0, 10.00, 1.0, "0",  ")"},
    {0xBD, 0, 11.00, 1.0, "-",  "_"},
    {0xBB, 0, 12.00, 1.0, "=",  "+"},
    {0x08, 0, 13.00, 2.0, "Backspace", nullptr},

    // --- row 1: QWERTY ------------------------------------------------------
    {0x09, 1,  0.00, 1.5, "Tab", nullptr},
    {0x51, 1,  1.50, 1.0, nullptr, nullptr}, // Q
    {0x57, 1,  2.50, 1.0, nullptr, nullptr}, // W
    {0x45, 1,  3.50, 1.0, nullptr, nullptr}, // E
    {0x52, 1,  4.50, 1.0, nullptr, nullptr}, // R
    {0x54, 1,  5.50, 1.0, nullptr, nullptr}, // T
    {0x59, 1,  6.50, 1.0, nullptr, nullptr}, // Y
    {0x55, 1,  7.50, 1.0, nullptr, nullptr}, // U
    {0x49, 1,  8.50, 1.0, nullptr, nullptr}, // I
    {0x4F, 1,  9.50, 1.0, nullptr, nullptr}, // O
    {0x50, 1, 10.50, 1.0, nullptr, nullptr}, // P
    {0xDB, 1, 11.50, 1.0, "[",  "{"},
    {0xDD, 1, 12.50, 1.0, "]",  "}"},
    {0xDC, 1, 13.50, 1.5, "\\", "|"},

    // --- row 2: home --------------------------------------------------------
    {0x14, 2,  0.00, 1.75, "Caps", nullptr},
    {0x41, 2,  1.75, 1.0, nullptr, nullptr}, // A
    {0x53, 2,  2.75, 1.0, nullptr, nullptr}, // S
    {0x44, 2,  3.75, 1.0, nullptr, nullptr}, // D
    {0x46, 2,  4.75, 1.0, nullptr, nullptr}, // F
    {0x47, 2,  5.75, 1.0, nullptr, nullptr}, // G
    {0x48, 2,  6.75, 1.0, nullptr, nullptr}, // H
    {0x4A, 2,  7.75, 1.0, nullptr, nullptr}, // J
    {0x4B, 2,  8.75, 1.0, nullptr, nullptr}, // K
    {0x4C, 2,  9.75, 1.0, nullptr, nullptr}, // L
    {0xBA, 2, 10.75, 1.0, ";",  ":"},
    {0xDE, 2, 11.75, 1.0, "'",  "\""},
    {0x0D, 2, 12.75, 2.25, "Enter", nullptr},

    // --- row 3: bottom letters ---------------------------------------------
    {0xA0, 3,  0.00, 2.25, "Shift", nullptr},
    {0x5A, 3,  2.25, 1.0, nullptr, nullptr}, // Z
    {0x58, 3,  3.25, 1.0, nullptr, nullptr}, // X
    {0x43, 3,  4.25, 1.0, nullptr, nullptr}, // C
    {0x56, 3,  5.25, 1.0, nullptr, nullptr}, // V
    {0x42, 3,  6.25, 1.0, nullptr, nullptr}, // B
    {0x4E, 3,  7.25, 1.0, nullptr, nullptr}, // N
    {0x4D, 3,  8.25, 1.0, nullptr, nullptr}, // M
    {0xBC, 3,  9.25, 1.0, ",",  "<"},
    {0xBE, 3, 10.25, 1.0, ".",  ">"},
    {0xBF, 3, 11.25, 1.0, "/",  "?"},
    {0xA1, 3, 12.25, 2.75, "Shift", nullptr},

    // --- row 4: modifiers ---------------------------------------------------
    {0xA2, 4,  0.00, 1.25, "Ctrl", nullptr},
    {0x5B, 4,  1.25, 1.25, "Win",  nullptr},
    {0xA4, 4,  2.50, 1.25, "Alt",  nullptr},
    {0x20, 4,  3.75, 6.25, "Space", nullptr},
    {0xA5, 4, 10.00, 1.25, "Alt",  nullptr},
    {0x5C, 4, 11.25, 1.25, "Win",  nullptr},
    {0x5D, 4, 12.50, 1.25, "Menu", nullptr},
    {0xA3, 4, 13.75, 1.25, "Ctrl", nullptr},

    // --- arrow cluster: inset one row, like a real inverted T ---------------
    {0x26, 3, 16.50, 1.0, "Up",    nullptr},
    {0x25, 4, 15.50, 1.0, "Left",  nullptr},
    {0x28, 4, 16.50, 1.0, "Down",  nullptr},
    {0x27, 4, 17.50, 1.0, "Right", nullptr},
};

} // namespace

const QVector<KeyCap> &keyCaps()
{
    return kCaps;
}

QString keyLegend(const KeyCap &cap)
{
    if (cap.label != nullptr)
        return QString::fromLatin1(cap.label);

    // Plain letter and digit caps carry no label in the table; their legend is
    // simply what the virtual key is.
    if (cap.vk >= 0x41 && cap.vk <= 0x5A)
        return QString(QChar(QLatin1Char(char(cap.vk))));
    if (cap.vk >= 0x30 && cap.vk <= 0x39)
        return QString(QChar(QLatin1Char(char(cap.vk))));

    return QString();
}

} // namespace pet
