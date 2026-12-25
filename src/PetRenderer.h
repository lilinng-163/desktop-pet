#pragma once

// ---------------------------------------------------------------------------
// The Bongo-Cat style desk scene.
//
// A cat sits behind a keyboard with a mouse off to its right.  Its left paw
// tracks whichever key you are holding down; its right paw rides the mouse and
// mirrors your real cursor's movement.  Everything is QPainter vector work in a
// fixed canvas, so the whole thing scales cleanly and needs no image assets.
// ---------------------------------------------------------------------------

#include "KeyboardLayout.h"
#include "MappingRule.h" // MBtnCount, for the mouse button array

#include <QColor>
#include <QIcon>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QString>

class QPainter;

namespace pet {

enum class Mood {
    Idle,       // sitting there, breathing, blinking
    Happy,      // just been clicked
    Drag,       // being carried around the desktop
    Surprised,  // poked
};

enum class KeyboardStyle {
    Wasd = 0, // compact game cluster beside the mouse
    Left = 1, // main typing block without the arrow island
    Full = 2, // current full keyboard
};

enum class CatTheme {
    Blue   = 0, // signature sky-blue & cream-white cat
    Ginger = 1, // warm tangerine tabby
    Tuxedo = 2, // sleek charcoal-ink cat
    Cream  = 3, // soft sakura cream-white cat
};

// One frame's worth of state.  The window derives this from the input it has
// seen and the elapsed time; the renderer is a pure function of it.
struct PetFrame {
    qreal   time   = 0.0; // seconds since start, drives idle motion
    qreal   breath = 0.0; // -1..1 breathing sinusoid
    qreal   blink  = 0.0; // 0 = open, 1 = fully shut
    QPointF gaze;         // -1..1 pupil offset, follows the real cursor
    Mood    mood   = Mood::Idle;
    CatTheme theme = CatTheme::Blue;
    QColor  body   = QColor(0x78, 0xA8, 0xE6); // synced with theme by default
    KeyboardStyle keyboardStyle = KeyboardStyle::Full;

    // --- what the user is doing right now ---------------------------------
    QSet<quint32> pressedKeys;               // virtual keys currently down
    bool          mouseButtons[MBtnCount] = {false, false, false, false, false};

    // --- positions, all in desk-surface units (see the renderer) ----------
    // The paws are smoothed by the window so they glide instead of
    // teleporting; mousePos is where the mouse sits on its pad, which the
    // window derives from the real cursor's position on screen.
    QPointF leftPaw;             // over the keyboard
    qreal   leftPawPress  = 0.0; // 0 = hovering, 1 = key fully depressed
    QPointF mousePos;            // on the mouse pad
    qreal   rightPawPress = 0.0; // 0 = resting, 1 = button held

    QString bubble;             // speech bubble text, empty for none
    qreal   bubbleOpacity = 0.0;
};

class PetRenderer {
public:
    // Draws the scene centred in `size`, leaving the painter's transform as it
    // was found.
    static void render(QPainter &painter, const QSize &size, const PetFrame &frame);

    // The same cat's head, cropped, for the window and tray icon.
    static QIcon makeIcon(int size = 64, CatTheme theme = CatTheme::Blue);

    // Canonical base coat colour for each built-in theme.
    static QColor themeBodyColor(CatTheme theme);

    // Canvas units, so the window can size and position itself consistently.
    static QSize canvasUnits();

    // Desk-surface geometry the window needs in order to drive the paws and
    // the mouse.  All of it is in the same unit space that PetFrame carries.
    static QPointF keyCentre(KeyboardStyle style, quint32 vk);
    static bool    hasKey(KeyboardStyle style, quint32 vk);
    // Where the left paw rests when nothing is held down.
    static QPointF leftPawRestPosition(KeyboardStyle style);
    // The area the mouse's centre may occupy on its pad.  The window maps the
    // real cursor's normalised screen position onto this rectangle.
    static QRectF  mouseTravelRect();
    static QPointF mouseRestPosition();
};

} // namespace pet
