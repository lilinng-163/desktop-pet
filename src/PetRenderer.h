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

// One frame's worth of state.  The window derives this from the input it has
// seen and the elapsed time; the renderer is a pure function of it.
struct PetFrame {
    qreal   time   = 0.0; // seconds since start, drives idle motion
    qreal   breath = 0.0; // -1..1 breathing sinusoid
    qreal   blink  = 0.0; // 0 = open, 1 = fully shut
    QPointF gaze;         // -1..1 pupil offset, follows the real cursor
    Mood    mood   = Mood::Idle;
    QColor  body   = QColor(0xF7, 0xB2, 0x67);

    // --- what the user is doing right now ---------------------------------
    QSet<quint32> pressedKeys;               // virtual keys currently down
    bool          mouseButtons[MBtnCount] = {false, false, false, false, false};

    // --- paw state, in canvas coordinates ---------------------------------
    // Smoothed by the window so the paws glide instead of teleporting.
    QPointF leftPaw;            // over the keyboard
    qreal   leftPawPress  = 0.0; // 0 = hovering, 1 = key fully depressed
    QPointF rightPawOffset;     // displacement from the mouse's centre
    qreal   rightPawPress = 0.0;

    QString bubble;             // speech bubble text, empty for none
    qreal   bubbleOpacity = 0.0;
};

class PetRenderer {
public:
    // Draws the scene centred in `size`, leaving the painter's transform as it
    // was found.
    static void render(QPainter &painter, const QSize &size, const PetFrame &frame);

    // The same cat's head, cropped, for the window and tray icon.
    static QIcon makeIcon(int size = 64);

    // Canvas units, so the window can size and position itself consistently.
    static QSize canvasUnits();

    // Canvas-space geometry the window needs in order to aim the left paw at a
    // key: the centre of that key's cap, and whether the key is on the board.
    static QPointF keyCentre(quint32 vk);
    static bool    hasKey(quint32 vk);
    // Where the left paw rests when nothing is held down.
    static QPointF leftPawRestPosition();
    // Centre of the drawn mouse.
    static QPointF mouseCentre();
};

} // namespace pet
