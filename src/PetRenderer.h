#pragma once

// ---------------------------------------------------------------------------
// The pet's artwork.
//
// Everything is drawn with QPainter in a fixed 120 x 145 "canvas unit" space
// and scaled to whatever pixel size the window happens to be, so the pet stays
// crisp at any size and the whole program ships without a single image file.
// ---------------------------------------------------------------------------

#include <QColor>
#include <QIcon>
#include <QPointF>
#include <QSize>
#include <QString>

class QPainter;

namespace pet {

enum class Mood {
    Idle,       // standing around, breathing, blinking
    Walk,       // wandering along the desktop
    Happy,      // just been petted / a rule fired
    Sleep,      // left alone for a while
    Drag,       // being carried
    Surprised,  // poked
};

// One frame's worth of animation state.  The window computes this from its
// timers and elapsed time; the renderer is a pure function of it.
struct PetFrame {
    qreal   time      = 0.0;  // seconds since start, drives idle motion
    qreal   breath    = 0.0;  // -1..1 breathing sinusoid
    qreal   blink     = 0.0;  // 0 = open, 1 = fully shut
    qreal   hop       = 0.0;  // 0..1 vertical bounce
    qreal   walkPhase = 0.0;  // radians, drives the alternating feet
    QPointF gaze;             // -1..1 pupil offset, follows the real cursor
    Mood    mood      = Mood::Idle;
    QColor  body      = QColor(0xF7, 0xB2, 0x67);

    QString bubble;           // speech bubble text, empty for none
    qreal   bubbleOpacity = 0.0;
};

class PetRenderer {
public:
    // Draws the pet centred in `size`.  The painter's transform is left as it
    // was found.
    static void render(QPainter &painter, const QSize &size, const PetFrame &frame);

    // Tray / window icon: the same cat, drawn once at `size`.
    static QIcon makeIcon(int size = 64);

    // Canvas units, exposed so the window can size itself consistently.
    static QSize canvasUnits() { return QSize(120, 145); }
};

} // namespace pet
