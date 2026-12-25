#include "PetRenderer.h"

#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QRadialGradient>
#include <QTransform>

#include <cmath>

namespace pet {

// ---------------------------------------------------------------------------
// The scene follows the Bongo Cat layout:
//
//   * one wide, soft silhouette for the cat -- head and body are a single blob
//     with the two ears cut into its top edge as an asymmetric pair (a small
//     pointed near ear, a taller far ear).  The face is turned to the left, and
//     the only things on it are two dot eyes and a tiny "omega" mouth;
//   * a desk edge running across the frame, with the cat clipped behind it;
//   * the keyboard and the mouse pad lying on that desk, both turned to match
//     it, and the keyboard facing the CAT rather than the viewer -- which is
//     why its legends read upside down from our side;
//   * two paws, each on the end of a limb that leaves the cat's body, drawn in
//     canvas space so the projection can never twist them.
// ---------------------------------------------------------------------------

namespace {

// ---------------------------------------------------------------------------
// Canvas
// ---------------------------------------------------------------------------

constexpr qreal kCanvasW = 270.0;
constexpr qreal kCanvasH = 178.0;

// ---------------------------------------------------------------------------
// The desk
//
// One plane, one transform.  The keyboard and the pad are rectangles placed in
// this space, which is what makes them line up: two objects sharing a plane
// cannot disagree about depth, whereas two hand-tuned quads always eventually
// will.
//
// The plane is symmetric about the middle of the frame and its near and far
// edges are horizontal.  That is what "sitting in front of the cat" looks like:
// the camera is square on, so lines running across the desk stay level on
// screen and only the lines running away from us converge.  Tilting those cross
// edges was what made the whole desk read as being on a slope.
// ---------------------------------------------------------------------------

constexpr qreal kDeskW = 210.0;
constexpr qreal kDeskH = 48.0;

QTransform deskTransform()
{
    static const QTransform transform = [] {
        const QPolygonF src{QPointF(0.0, 0.0), QPointF(kDeskW, 0.0),
                            QPointF(kDeskW, kDeskH), QPointF(0.0, kDeskH)};
        const QPolygonF dst{QPointF(46.0, 96.0), QPointF(224.0, 96.0),
                            QPointF(260.0, 144.0), QPointF(10.0, 144.0)};
        QTransform t;
        QTransform::quadToQuad(src, dst, t);
        return t;
    }();
    return transform;
}

// The desk's back edge, extended past the plane so it crosses the whole frame.
// Level, because the camera is.
constexpr qreal kEdgeLx = -10.0;
constexpr qreal kEdgeLy = 96.0;
constexpr qreal kEdgeRx = 280.0;
constexpr qreal kEdgeRy = 96.0;

// ---------------------------------------------------------------------------
// Keyboard
//
// Board space is the flat layout the key table describes, with the origin at
// the corner by the Esc key *as the typist sees it*.  The typist is the cat, so
// the board is turned through 180 degrees on its way onto the desk: we sit
// opposite the cat and therefore see its keyboard backwards.
// ---------------------------------------------------------------------------

constexpr qreal kKeyPitch = 8.1;
constexpr qreal kKeyGap   = 0.95;
constexpr qreal kKeyDepth = 1.15;

struct KeyboardView {
    const QVector<KeyCap> *caps;
    qreal units;
    int rows;
    QRectF deskRect;
};

const QVector<KeyCap> &wasdCaps()
{
    // A tight four-row cluster: the keys a left hand can naturally reach while
    // the other hand stays on the mouse.  Positions are local to this view so
    // it gets a fitted plate instead of leaving an empty full-keyboard shell.
    static const QVector<KeyCap> caps = {
        {0x09, 0, 0.00, 1.25, "Tab",   nullptr},
        {0x51, 0, 1.25, 1.00, "Q",     nullptr},
        {0x57, 0, 2.25, 1.00, "W",     nullptr},
        {0x45, 0, 3.25, 1.00, "E",     nullptr},
        {0x52, 0, 4.25, 1.00, "R",     nullptr},
        {0x14, 1, 0.00, 1.25, "Caps",  nullptr},
        {0x41, 1, 1.25, 1.00, "A",     nullptr},
        {0x53, 1, 2.25, 1.00, "S",     nullptr},
        {0x44, 1, 3.25, 1.00, "D",     nullptr},
        {0x46, 1, 4.25, 1.00, "F",     nullptr},
        {0xA0, 2, 0.00, 1.25, "Shift", nullptr},
        {0x5A, 2, 1.25, 1.00, "Z",     nullptr},
        {0x58, 2, 2.25, 1.00, "X",     nullptr},
        {0x43, 2, 3.25, 1.00, "C",     nullptr},
        {0x56, 2, 4.25, 1.00, "V",     nullptr},
        {0xA2, 3, 0.00, 1.25, "Ctrl",  nullptr},
        {0xA4, 3, 1.25, 1.25, "Alt",   nullptr},
        {0x20, 3, 2.50, 2.75, "Space", nullptr},
    };
    return caps;
}

const QVector<KeyCap> &leftBlockCaps()
{
    static const QVector<KeyCap> caps = [] {
        QVector<KeyCap> result;
        for (const KeyCap &cap : keyCaps()) {
            if (cap.x < kAlnumBlockUnits)
                result.append(cap);
        }
        return result;
    }();
    return caps;
}

KeyboardView keyboardView(KeyboardStyle style)
{
    switch (style) {
    case KeyboardStyle::Wasd:
        return {&wasdCaps(), 5.25, 4, QRectF(103.0, 3.0, 52.0, 39.0)};
    case KeyboardStyle::Left:
        return {&leftBlockCaps(), kAlnumBlockUnits, kRowCount,
                QRectF(66.0, 4.0, 134.0, 38.0)};
    case KeyboardStyle::Full:
    default:
        return {&keyCaps(), kBoardUnits, kRowCount,
                QRectF(62.0, 4.0, 138.0, 38.0)};
    }
}

qreal boardWidth(const KeyboardView &view)
{
    return view.units * kKeyPitch - kKeyGap;
}

qreal boardHeight(const KeyboardView &view)
{
    return view.rows * kKeyPitch - kKeyGap;
}

QTransform boardTransform(KeyboardStyle style)
{
    const KeyboardView view = keyboardView(style);
    QTransform place;
    // A 180 degree turn about the board's centre: board (0,0), the typist's
    // upper-left corner, arrives at the desk's near-right.
    place.translate(view.deskRect.right(), view.deskRect.bottom());
    place.rotate(180.0);
    place.scale(view.deskRect.width() / boardWidth(view),
                view.deskRect.height() / boardHeight(view));
    // Qt composes row-vectors: `a * b` applies a first.  The board has to
    // reach desk space before the desk reaches the canvas, so the desk
    // transform goes on the right.
    return place * deskTransform();
}

// ---------------------------------------------------------------------------
// Mouse pad
// ---------------------------------------------------------------------------

// Pad space, and where it sits on the desk.  Its depth band matches the
// keyboard's, so the two read as sitting side by side on the same table.
constexpr qreal kPadW = 90.0;
constexpr qreal kPadH = 42.0;

constexpr qreal kPadX = 2.0;
constexpr qreal kPadY = 3.0;
constexpr qreal kPadDw = 54.0;
constexpr qreal kPadDh = 40.0;

constexpr qreal kMouseW = 19.0;
constexpr qreal kMouseH = 23.0;
constexpr qreal kMouseDepth = 4.0;
constexpr qreal kPadMargin = 1.5;

QTransform padTransform()
{
    static const QTransform transform = [] {
        QTransform place;
        place.translate(kPadX, kPadY);
        place.scale(kPadDw / kPadW, kPadDh / kPadH);
        // Qt composes row-vectors: `a * b` applies a first.  The board has to
        // reach desk space before the desk reaches the canvas, so the desk
        // transform goes on the right.
        return place * deskTransform();
    }();
    return transform;
}

// ---------------------------------------------------------------------------
// Cat
// ---------------------------------------------------------------------------

// Softly rounded cat ears: quadratic curves replace razor-sharp polygons so
// the ears read as plush and organic while staying crisp at small window sizes.
QPainterPath roundedEarPath(const QPointF &outerBase, const QPointF &tip,
                            const QPointF &innerBase, qreal tipRound = 0.14)
{
    const QPointF tipLeft  = tip + (outerBase - tip) * tipRound;
    const QPointF tipRight = tip + (innerBase - tip) * tipRound;
    const QPointF ctrlOuter = (outerBase + tipLeft) * 0.5
                              + QPointF((outerBase.x() < tip.x() ? -3.4 : 3.4), -1.8);
    const QPointF ctrlInner = (innerBase + tipRight) * 0.5
                              + QPointF((innerBase.x() > tip.x() ? 2.4 : -2.4), -2.2);

    QPainterPath path;
    path.moveTo(outerBase);
    path.quadTo(ctrlOuter, tipLeft);
    path.quadTo(tip, tipRight);
    path.quadTo(ctrlInner, innerBase);
    path.closeSubpath();
    return path;
}

QPainterPath innerEarPath(const QPointF &outerBase, const QPointF &tip,
                          const QPointF &innerBase)
{
    const QPointF mid((outerBase.x() + tip.x() + innerBase.x()) / 3.0,
                      (outerBase.y() + tip.y() + innerBase.y()) / 3.0);
    auto shrink = [&mid](const QPointF &q, qreal t) { return q + (mid - q) * t; };

    return roundedEarPath(shrink(outerBase, 0.34),
                          shrink(tip, 0.28),
                          shrink(innerBase, 0.34),
                          0.18);
}

// The camera is square on to the cat -- we are sitting opposite it -- so the
// skull is a soft slightly-wider-than-tall round silhouette, and the face sits
// comfortably in the centre.
constexpr qreal kHeadX  = 128.0;
constexpr qreal kHeadY  = 69.0;
constexpr qreal kHeadRx = 58.5;
constexpr qreal kHeadRy = 53.5;

const QPointF kEarLeftOuter(74.5, 48.0);
const QPointF kEarLeftTip(89.5, 6.5);
const QPointF kEarLeftInner(124.0, 29.0);

const QPointF kEarRightOuter(181.5, 50.0);
const QPointF kEarRightTip(166.5, 8.5);
const QPointF kEarRightInner(132.0, 29.0);

const QPainterPath &earOuterLeft()
{
    static const QPainterPath p = roundedEarPath(kEarLeftOuter, kEarLeftTip, kEarLeftInner);
    return p;
}

const QPainterPath &earOuterRight()
{
    static const QPainterPath p = roundedEarPath(kEarRightOuter, kEarRightTip, kEarRightInner);
    return p;
}

const QPainterPath &earInnerLeft()
{
    static const QPainterPath p = innerEarPath(kEarLeftOuter, kEarLeftTip, kEarLeftInner);
    return p;
}

const QPainterPath &earInnerRight()
{
    static const QPainterPath p = innerEarPath(kEarRightOuter, kEarRightTip, kEarRightInner);
    return p;
}

QPainterPath catBodyPath()
{
    QPainterPath head;
    head.addEllipse(QPointF(kHeadX, kHeadY), kHeadRx, kHeadRy);

    QPainterPath shoulders;
    // Narrow enough that the outline flows out of the head instead of
    // turning into one wide slab with a face on it.
    shoulders.addEllipse(QPointF(kHeadX, 134.0), 77.0, 46.0);

    return head.united(earOuterLeft()).united(earOuterRight()).united(shoulders);
}

// Face, centred on the skull.
constexpr qreal kEyeNearX = 104.5;
constexpr qreal kEyeNearY = 71.5;
constexpr qreal kEyeFarX  = 151.5;
constexpr qreal kEyeFarY  = 71.5;
constexpr qreal kEyeR     = 6.4;

constexpr qreal kMouthX = 128.0;
constexpr qreal kMouthY = 84.5;

// ---------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------

QColor shade(const QColor &c, int delta)
{
    return QColor(qBound(0, c.red() + delta, 255),
                  qBound(0, c.green() + delta, 255),
                  qBound(0, c.blue() + delta, 255),
                  c.alpha());
}

QColor withAlpha(const QColor &c, int alpha)
{
    return QColor(c.red(), c.green(), c.blue(), qBound(0, alpha, 255));
}

struct Palette {
    QColor body;
    QColor bodyShade;
    QColor bodyDeep;
    QColor bodyLight;
    QColor white;
    QColor muzzleShadow;
    QColor earTop;
    QColor earBottom;
    QColor blush;
    QColor stripe;
    QColor whisker;
    QColor eye;
    QColor eyeBounce;
    QColor nose;
    QColor accent;
    QColor accentLight;
    QColor accentShade;
    QColor accentGlow;

    QColor plateTop;
    QColor plateBottom;
    QColor plateWall;
    QColor keywell;
    QColor capTop;
    QColor capBottom;
    QColor capWall;
    QColor modTop;
    QColor modBottom;
    QColor modWall;
    QColor spaceTop;
    QColor spaceBottom;
    QColor spaceWall;
    QColor capPressTop;
    QColor capPressBottom;
    QColor capPressWall;
    QColor legend;
    QColor legendMod;
    QColor legendPress;

    QColor padTop;
    QColor padBottom;
    QColor padWall;
    QColor padStitch;

    QColor mouseTop;
    QColor mouseBottom;
    QColor mouseWall;
    QColor mouseSeam;

    QColor bubbleBorder;
    QColor bubbleText;

    explicit Palette(CatTheme theme, const QColor &customBody)
    {
        switch (theme) {
        case CatTheme::Ginger:
            body        = QColor(0xF0, 0xA2, 0x60);
            bodyLight   = QColor(0xFF, 0xC6, 0x8F);
            bodyShade   = QColor(0xC9, 0x76, 0x38);
            bodyDeep    = QColor(0x9E, 0x55, 0x22);
            white       = QColor(0xFF, 0xFA, 0xF3);
            muzzleShadow= QColor(0xDF, 0xC9, 0xB2, 120);
            earTop      = QColor(0xFF, 0xDC, 0xC4);
            earBottom   = QColor(0xF5, 0xA8, 0x90);
            blush       = QColor(0xFF, 0x8D, 0x85);
            stripe      = QColor(0xB8, 0x62, 0x28, 175);
            whisker     = QColor(0x96, 0x50, 0x22, 95);
            eye         = QColor(0x2B, 0x23, 0x20);
            eyeBounce   = QColor(0xF5, 0xB9, 0x82, 96);
            nose        = QColor(0xEA, 0x7A, 0x6B);
            accent      = QColor(0x4E, 0x9E, 0xD6);
            accentLight = QColor(0x72, 0xBA, 0xEA);
            accentShade = QColor(0x36, 0x7B, 0xB0);
            accentGlow  = QColor(0x55, 0xA6, 0xE0, 88);
            plateTop    = QColor(0xDE, 0xE2, 0xEA);
            plateBottom = QColor(0xC8, 0xCF, 0xDB);
            plateWall   = QColor(0x9E, 0xA8, 0xB8);
            keywell     = QColor(0xA7, 0xB0, 0xBF);
            modTop      = QColor(0xF4, 0xEB, 0xE1);
            modBottom   = QColor(0xE8, 0xDB, 0xCC);
            modWall     = QColor(0xC4, 0xB5, 0xA4);
            spaceTop    = QColor(0xF8, 0xE4, 0xCE);
            spaceBottom = QColor(0xEE, 0xD2, 0xB5);
            spaceWall   = QColor(0xC9, 0xA9, 0x8A);
            padTop      = QColor(0xB9, 0xC1, 0xCE);
            padBottom   = QColor(0xA6, 0xB0, 0xC0);
            padWall     = QColor(0x83, 0x8F, 0xA2);
            padStitch   = QColor(0x88, 0x94, 0xA8);
            bubbleBorder= QColor(0xC9, 0x81, 0x46);
            bubbleText  = QColor(0x33, 0x28, 0x22);
            break;

        case CatTheme::Tuxedo:
            body        = QColor(0x3C, 0x47, 0x59);
            bodyLight   = QColor(0x5D, 0x6B, 0x82);
            bodyShade   = QColor(0x24, 0x2D, 0x3A);
            bodyDeep    = QColor(0x16, 0x1C, 0x26);
            white       = QColor(0xF7, 0xFA, 0xFF);
            muzzleShadow= QColor(0xBD, 0xC9, 0xD8, 120);
            earTop      = QColor(0xF4, 0xC2, 0xC8);
            earBottom   = QColor(0xDA, 0x93, 0x9E);
            blush       = QColor(0xF5, 0x8D, 0x9C);
            stripe      = QColor(0x1E, 0x26, 0x33, 185);
            whisker     = QColor(0xD8, 0xE2, 0xEE, 105);
            eye         = QColor(0x15, 0x1D, 0x29);
            eyeBounce   = QColor(0x94, 0xB8, 0xE2, 115);
            nose        = QColor(0xF2, 0x8F, 0x9C);
            accent      = QColor(0xFF, 0x8D, 0x6B);
            accentLight = QColor(0xFF, 0xAA, 0x8A);
            accentShade = QColor(0xD9, 0x64, 0x44);
            accentGlow  = QColor(0xFF, 0x91, 0x6E, 92);
            plateTop    = QColor(0xD4, 0xDC, 0xE8);
            plateBottom = QColor(0xBD, 0xC7, 0xD6);
            plateWall   = QColor(0x91, 0x9E, 0xB0);
            keywell     = QColor(0x9B, 0xA6, 0xB8);
            modTop      = QColor(0xE1, 0xE8, 0xF2);
            modBottom   = QColor(0xD0, 0xDA, 0xE8);
            modWall     = QColor(0xA4, 0xB2, 0xC6);
            spaceTop    = QColor(0xE5, 0xEC, 0xF5);
            spaceBottom = QColor(0xD5, 0xDF, 0xEC);
            spaceWall   = QColor(0xA9, 0xB6, 0xC9);
            padTop      = QColor(0x9F, 0xAB, 0xBD);
            padBottom   = QColor(0x8C, 0x99, 0xAD);
            padWall     = QColor(0x6D, 0x7A, 0x8E);
            padStitch   = QColor(0x72, 0x80, 0x95);
            bubbleBorder= QColor(0x52, 0x64, 0x7E);
            bubbleText  = QColor(0x20, 0x2C, 0x3C);
            break;

        case CatTheme::Cream:
            body        = QColor(0xF2, 0xEC, 0xE4);
            bodyLight   = QColor(0xFF, 0xFD, 0xFA);
            bodyShade   = QColor(0xD2, 0xC6, 0xB8);
            bodyDeep    = QColor(0xB4, 0xA5, 0x95);
            white       = QColor(0xFF, 0xFE, 0xFC);
            muzzleShadow= QColor(0xD9, 0xCE, 0xC1, 110);
            earTop      = QColor(0xFF, 0xD4, 0xDC);
            earBottom   = QColor(0xF5, 0xA4, 0xB5);
            blush       = QColor(0xFF, 0x9C, 0xAE);
            stripe      = QColor(0xC2, 0xB2, 0xA0, 165);
            whisker     = QColor(0xA6, 0x95, 0x83, 105);
            eye         = QColor(0x2D, 0x29, 0x30);
            eyeBounce   = QColor(0xF2, 0xB8, 0xC8, 105);
            nose        = QColor(0xF0, 0x84, 0x98);
            accent      = QColor(0xEF, 0x79, 0x90);
            accentLight = QColor(0xFA, 0x9A, 0xAD);
            accentShade = QColor(0xCC, 0x56, 0x6E);
            accentGlow  = QColor(0xF2, 0x84, 0x9B, 90);
            plateTop    = QColor(0xE1, 0xDF, 0xE5);
            plateBottom = QColor(0xCC, 0xC9, 0xD2);
            plateWall   = QColor(0xA5, 0xA0, 0xAE);
            keywell     = QColor(0xAE, 0xA9, 0xB8);
            modTop      = QColor(0xF7, 0xEC, 0xF0);
            modBottom   = QColor(0xEB, 0xDC, 0xE2);
            modWall     = QColor(0xC7, 0xB3, 0xBC);
            spaceTop    = QColor(0xFA, 0xE6, 0xEC);
            spaceBottom = QColor(0xF0, 0xD5, 0xDE);
            spaceWall   = QColor(0xCC, 0xAE, 0xB8);
            padTop      = QColor(0xC5, 0xC2, 0xCE);
            padBottom   = QColor(0xB3, 0xAF, 0xBE);
            padWall     = QColor(0x90, 0x8B, 0x9D);
            padStitch   = QColor(0x94, 0x8F, 0xA1);
            bubbleBorder= QColor(0xD8, 0x7A, 0x8E);
            bubbleText  = QColor(0x32, 0x28, 0x2E);
            break;

        case CatTheme::Blue:
        default:
            body        = customBody.isValid() ? customBody : QColor(0x78, 0xA8, 0xE6);
            bodyLight   = shade(body, 28);
            bodyShade   = shade(body, -42);
            bodyDeep    = shade(body, -68);
            white       = QColor(0xFA, 0xFC, 0xFF);
            muzzleShadow= QColor(0xBD, 0xCE, 0xE4, 125);
            earTop      = QColor(0xFF, 0xDA, 0xCE);
            earBottom   = QColor(0xF5, 0xAD, 0x9E);
            blush       = QColor(0xFF, 0x96, 0xA4);
            stripe      = shade(body, -52);
            stripe.setAlpha(170);
            whisker     = shade(body, -64);
            whisker.setAlpha(92);
            eye         = QColor(0x1E, 0x31, 0x45);
            eyeBounce   = QColor(0x88, 0xC2, 0xF6, 104);
            nose        = QColor(0xFF, 0x92, 0x72);
            accent      = QColor(0xFF, 0x8E, 0x64);
            accentLight = QColor(0xFF, 0xAA, 0x82);
            accentShade = QColor(0xD9, 0x67, 0x42);
            accentGlow  = QColor(0xFF, 0x94, 0x6B, 92);
            plateTop    = QColor(0xDC, 0xE3, 0xEE);
            plateBottom = QColor(0xC4, 0xCE, 0xDC);
            plateWall   = QColor(0x99, 0xA6, 0xB8);
            keywell     = QColor(0xA4, 0xB0, 0xC2);
            modTop      = QColor(0xE8, 0xF0, 0xFA);
            modBottom   = QColor(0xD8, 0xE4, 0xF3);
            modWall     = QColor(0xB0, 0xC0, 0xD5);
            spaceTop    = QColor(0xEC, 0xF3, 0xFC);
            spaceBottom = QColor(0xDE, 0xE9, 0xF8);
            spaceWall   = QColor(0xB4, 0xC5, 0xDC);
            padTop      = QColor(0xBD, 0xC8, 0xD7);
            padBottom   = QColor(0xAA, 0xB7, 0xC8);
            padWall     = QColor(0x84, 0x93, 0xA7);
            padStitch   = QColor(0x89, 0x98, 0xAC);
            bubbleBorder= QColor(0x52, 0x80, 0xBC);
            bubbleText  = QColor(0x22, 0x35, 0x49);
            break;
        }

        capTop        = QColor(0xFF, 0xFF, 0xFF);
        capBottom     = QColor(0xF1, 0xF5, 0xFA);
        capWall       = QColor(0xC2, 0xCC, 0xDA);
        capPressTop   = accentLight;
        capPressBottom= accent;
        capPressWall  = accentShade;
        legend        = QColor(0x36, 0x45, 0x58);
        legendMod     = QColor(0x45, 0x5A, 0x73);
        legendPress   = QColor(0xFF, 0xFF, 0xFF);

        mouseTop      = QColor(0xFF, 0xFF, 0xFF);
        mouseBottom   = QColor(0xEC, 0xF1, 0xF8);
        mouseWall     = QColor(0xB8, 0xC3, 0xD3);
        mouseSeam     = QColor(0xC5, 0xD0, 0xDF);
    }
};

// Draws `face` with a faked extrusion of `depth` towards the viewer (+y)
// and a soft vertical gradient across the top surface.
void drawExtrudedGradient(QPainter &p, const QPainterPath &face, qreal depth,
                          const QColor &topColor, const QColor &bottomColor,
                          const QColor &wallColor)
{
    p.setPen(Qt::NoPen);
    if (depth > 0.01) {
        p.setBrush(wallColor);
        p.drawPath(face.translated(0.0, depth));
    }
    const QRectF b = face.boundingRect();
    QLinearGradient grad(b.left(), b.top(), b.left(), b.bottom());
    grad.setColorAt(0.0, topColor);
    grad.setColorAt(1.0, bottomColor);
    p.setBrush(grad);
    p.drawPath(face);
}

bool isModifierCap(const KeyCap &cap)
{
    if (cap.vk == 0x20) // Space gets its own signature tint
        return false;
    if (cap.w > 1.05)
        return true;
    // Arrow cluster
    if (cap.vk == 0x25 || cap.vk == 0x26 || cap.vk == 0x27 || cap.vk == 0x28)
        return true;
    return false;
}

// ---------------------------------------------------------------------------
// Keyboard geometry lookups (board space)
// ---------------------------------------------------------------------------

QRectF capRect(const KeyCap &cap)
{
    return QRectF(cap.x * kKeyPitch, cap.row * kKeyPitch,
                  cap.w * kKeyPitch - kKeyGap, kKeyPitch - kKeyGap);
}

const QHash<quint32, QPointF> &keyCentreMap(KeyboardStyle style)
{
    static const QHash<quint32, QPointF> wasd = [] {
        QHash<quint32, QPointF> m;
        for (const KeyCap &cap : wasdCaps()) {
            if (cap.vk == 0)
                continue;
            m.insert(cap.vk, capRect(cap).center());
        }
        return m;
    }();
    static const QHash<quint32, QPointF> left = [] {
        QHash<quint32, QPointF> m;
        for (const KeyCap &cap : leftBlockCaps()) {
            if (cap.vk != 0)
                m.insert(cap.vk, capRect(cap).center());
        }
        return m;
    }();
    static const QHash<quint32, QPointF> full = [] {
        QHash<quint32, QPointF> m;
        for (const KeyCap &cap : keyCaps()) {
            if (cap.vk != 0)
                m.insert(cap.vk, capRect(cap).center());
        }
        return m;
    }();

    switch (style) {
    case KeyboardStyle::Wasd: return wasd;
    case KeyboardStyle::Left: return left;
    case KeyboardStyle::Full:
    default:                  return full;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

namespace {

void drawKeyboard(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const KeyboardView view = keyboardView(f.keyboardStyle);
    const QRectF plateRect(-2.0, -2.0,
                           boardWidth(view) + 4.0,
                           boardHeight(view) + 4.0);
    QPainterPath plate;
    plate.addRoundedRect(plateRect, 3.4, 3.4);

    // Two-pass soft contact shadow anchors the keyboard naturally to the desk.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, 24));
    p.drawPath(plate.translated(0.0, 6.2));
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, 36));
    p.drawPath(plate.translated(0.0, 4.4));

    drawExtrudedGradient(p, plate, 3.1, pal.plateTop, pal.plateBottom, pal.plateWall);

    // Crisp specular edge along the brushed aluminum top bezel.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0xFF, 0xFF, 0xFF, 150), 0.55));
    p.drawRoundedRect(plateRect.adjusted(0.35, 0.35, -0.35, -0.35), 3.1, 3.1);

    // Recessed keywell plate gives the gaps between keycaps real mechanical depth.
    // On the Full layout, keep the recess fitted around the main block so the
    // brushed deck above the inverted-T arrow cluster stays clean and solid.
    p.setPen(Qt::NoPen);
    p.setBrush(pal.keywell);
    if (f.keyboardStyle == KeyboardStyle::Full) {
        const qreal mainW = kAlnumBlockUnits * kKeyPitch - kKeyGap;
        p.drawRoundedRect(QRectF(-0.7, -0.7, mainW + 1.4, boardHeight(view) + 1.4), 2.0, 2.0);
        // Compact recess behind the inverted-T arrow island.
        const qreal arrowX = 15.5 * kKeyPitch - 0.6;
        const qreal arrowY = 3.0 * kKeyPitch - 0.6;
        p.drawRoundedRect(QRectF(arrowX, arrowY + kKeyPitch,
                                 3.0 * kKeyPitch - kKeyGap + 1.2,
                                 kKeyPitch - kKeyGap + 1.2), 1.6, 1.6);
        p.drawRoundedRect(QRectF(16.5 * kKeyPitch - 0.6, arrowY,
                                 kKeyPitch - kKeyGap + 1.2,
                                 2.0 * kKeyPitch - kKeyGap + 1.2), 1.6, 1.6);
    } else {
        const QRectF wellRect(-0.7, -0.7,
                              boardWidth(view) + 1.4,
                              boardHeight(view) + 1.4);
        p.drawRoundedRect(wellRect, 2.0, 2.0);
    }

    QFont font;
    font.setBold(true);

    for (const KeyCap &cap : *view.caps) {
        const QRectF r = capRect(cap);
        const bool down = (cap.vk != 0) && f.pressedKeys.contains(cap.vk);
        const bool isSpace = (cap.vk == 0x20);
        const bool isMod = isModifierCap(cap);

        const QRectF face = down ? r.translated(0.0, kKeyDepth) : r;
        const qreal depth = down ? 0.25 : kKeyDepth;

        // Warm halo glow around depressed keys makes live keystrokes unmistakable.
        if (down) {
            QPainterPath glow;
            glow.addRoundedRect(face.adjusted(-0.8, -0.8, 0.8, 0.8), 2.0, 2.0);
            p.setPen(Qt::NoPen);
            p.setBrush(pal.accentGlow);
            p.drawPath(glow);
        }

        const QColor &topC  = down    ? pal.capPressTop
                            : isSpace ? pal.spaceTop
                            : isMod   ? pal.modTop
                                      : pal.capTop;
        const QColor &botC  = down    ? pal.capPressBottom
                            : isSpace ? pal.spaceBottom
                            : isMod   ? pal.modBottom
                                      : pal.capBottom;
        const QColor &wallC = down    ? pal.capPressWall
                            : isSpace ? pal.spaceWall
                            : isMod   ? pal.modWall
                                      : pal.capWall;

        QPainterPath shape;
        shape.addRoundedRect(face, 1.35, 1.35);
        drawExtrudedGradient(p, shape, depth, topC, botC, wallC);

        // Subtle sculpted keycap top-rim bevel.
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(down ? QColor(0xFF, 0xFF, 0xFF, 110)
                           : QColor(0xFF, 0xFF, 0xFF, 185), 0.42));
        p.drawRoundedRect(face.adjusted(0.32, 0.32, -0.32, -0.32), 1.1, 1.1);

        // Subtle tactile homing bar on F and J.
        if (cap.vk == 0x46 || cap.vk == 0x4A) {
            p.setPen(QPen(down ? QColor(0xFF, 0xFF, 0xFF, 170)
                               : withAlpha(pal.legend, 100),
                          0.55, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(face.center().x() - 1.15, face.bottom() - 1.15),
                       QPointF(face.center().x() + 1.15, face.bottom() - 1.15));
        }

        const QString legend = keyLegend(cap);
        if (legend.isEmpty())
            continue;

        qreal size = (legend.size() == 1) ? 4.35 : 3.15;
        if (cap.w >= 1.4)
            size = 2.95;
        if (cap.w >= 2.0)
            size = 2.6;

        font.setPixelSize(qMax(2, qRound(size)));
        p.setFont(font);

        const QFontMetricsF fm(font);
        const qreal advance = fm.horizontalAdvance(legend);
        if (advance > face.width() - 1.1 && advance > 0.0) {
            font.setPixelSize(qMax(2, int(font.pixelSize() * (face.width() - 1.1) / advance)));
            p.setFont(font);
        }

        p.setPen(down ? pal.legendPress : (isMod ? pal.legendMod : pal.legend));
        p.drawText(face, Qt::AlignCenter, legend);
    }
}

// ---------------------------------------------------------------------------
// Mouse pad and mouse
// ---------------------------------------------------------------------------

void drawMousePad(QPainter &p, const Palette &pal)
{
    const QRectF padRect(0.0, 0.0, kPadW, kPadH);
    QPainterPath face;
    face.addRoundedRect(padRect, 5.5, 5.5);

    // Soft two-step desk shadow.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, 22));
    p.drawPath(face.translated(0.0, 5.8));
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, 32));
    p.drawPath(face.translated(0.0, 4.2));

    drawExtrudedGradient(p, face, 2.7, pal.padTop, pal.padBottom, pal.padWall);

    // Delicate inner top highlight along the woven mat bevel.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0xFF, 0xFF, 0xFF, 95), 0.7));
    p.drawRoundedRect(padRect.adjusted(0.6, 0.6, -0.6, -0.6), 5.0, 5.0);

    // Clean stitched perimeter.
    p.setPen(QPen(withAlpha(pal.padStitch, 200), 0.85, Qt::DashLine, Qt::RoundCap));
    p.drawRoundedRect(padRect.adjusted(3.2, 3.2, -3.2, -3.2), 3.4, 3.4);
}

// The dome and the buttons are the *front* of a mouse, and the front faces away
// from whoever is using it -- and the user here is the cat, sitting on the far
// side of the desk.  So the button end has to be the one nearest us, not the
// one nearest the cat.
QPainterPath mouseBodyPath(const QPointF &c)
{
    const QRectF r(c.x() - kMouseW / 2.0, c.y() - kMouseH / 2.0, kMouseW, kMouseH);
    const qreal x0 = r.left();
    const qreal x1 = r.right();
    const qreal y0 = r.top();     // the palm end, towards the cat
    const qreal y1 = r.bottom();  // the button end, towards us
    const qreal rb = r.width() * 0.38; // smaller radius at the palm end
    const qreal rf = r.width() * 0.50; // fully domed at the front

    QPainterPath path;
    path.moveTo(x0, y0 + rb);
    path.arcTo(QRectF(x0, y0, rb * 2.0, rb * 2.0), 180.0, -90.0);
    path.lineTo(x1 - rb, y0);
    path.arcTo(QRectF(x1 - rb * 2.0, y0, rb * 2.0, rb * 2.0), 90.0, -90.0);
    path.lineTo(x1, y1 - rf);
    path.arcTo(QRectF(x1 - rf * 2.0, y1 - rf * 2.0, rf * 2.0, rf * 2.0), 0.0, -90.0);
    path.lineTo(x0 + rf, y1);
    path.arcTo(QRectF(x0, y1 - rf * 2.0, rf * 2.0, rf * 2.0), 270.0, -90.0);
    path.closeSubpath();
    return path;
}

void drawMouse(QPainter &p, const PetFrame &f, const Palette &pal, const QPointF &at)
{
    const QPainterPath body = mouseBodyPath(at);
    const QRectF box = body.boundingRect();

    // Soft grounded shadow beneath the mouse.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, 46));
    p.drawPath(body.translated(0.4, kMouseDepth + 1.5));

    drawExtrudedGradient(p, body, kMouseDepth, pal.mouseTop, pal.mouseBottom, pal.mouseWall);

    const qreal wheelHalfW = 2.0;
    const qreal buttonH = kMouseH * 0.45;
    const qreal cx = box.center().x();
    const qreal seamY = box.bottom() - buttonH;

    const QRectF leftCap(box.left(), seamY,
                         cx - wheelHalfW - box.left(), buttonH);
    const QRectF rightCap(cx + wheelHalfW, seamY,
                          box.right() - cx - wheelHalfW, buttonH);

    // Highlight active buttons inside the sculpted mouse shell.
    p.save();
    p.setClipPath(body, Qt::IntersectClip);
    p.setPen(Qt::NoPen);
    if (f.mouseButtons[MBtnLeft]) {
        QLinearGradient lg(leftCap.left(), leftCap.top(), leftCap.left(), leftCap.bottom());
        lg.setColorAt(0.0, pal.capPressTop);
        lg.setColorAt(1.0, pal.capPressBottom);
        p.setBrush(lg);
        p.drawRect(leftCap);
    }
    if (f.mouseButtons[MBtnRight]) {
        QLinearGradient rg(rightCap.left(), rightCap.top(), rightCap.left(), rightCap.bottom());
        rg.setColorAt(0.0, pal.capPressTop);
        rg.setColorAt(1.0, pal.capPressBottom);
        p.setBrush(rg);
        p.drawRect(rightCap);
    }

    // Crisp subtle T-seam separating the left/right buttons from the palm shell.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.mouseSeam, 0.72));
    p.drawLine(QPointF(box.left(), seamY), QPointF(box.right(), seamY));
    p.drawLine(QPointF(cx, seamY), QPointF(cx, box.bottom()));
    p.restore();

    // Recessed scroll-wheel channel and tactile wheel capsule.
    const QRectF well(cx - wheelHalfW - 0.55, seamY + 2.1, wheelHalfW * 2.0 + 1.1, 8.2);
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(pal.mouseWall, 150));
    p.drawRoundedRect(well, 2.0, 2.0);

    const QRectF wheel(cx - wheelHalfW + 0.15, seamY + 2.6, wheelHalfW * 2.0 - 0.3, 7.2);
    p.setBrush(f.mouseButtons[MBtnMiddle] ? pal.capPressBottom : pal.plateWall);
    p.drawRoundedRect(wheel, 1.5, 1.5);

    // Tiny status LED dot on the upper palm shell.
    const bool anyBtn = f.mouseButtons[MBtnLeft] || f.mouseButtons[MBtnRight]
                        || f.mouseButtons[MBtnMiddle] || f.mouseButtons[MBtnX1]
                        || f.mouseButtons[MBtnX2];
    p.setBrush(anyBtn ? pal.accent : withAlpha(pal.body, 140));
    p.drawEllipse(QPointF(cx, seamY - 3.6), 1.05, 1.05);
}

// ---------------------------------------------------------------------------
// Cat
// ---------------------------------------------------------------------------

void drawSparkle(QPainter &p, const QPointF &c, qreal r, const QColor &color)
{
    QPainterPath star;
    star.moveTo(c.x(), c.y() - r);
    star.quadTo(c.x(), c.y(), c.x() + r, c.y());
    star.quadTo(c.x(), c.y(), c.x(), c.y() + r);
    star.quadTo(c.x(), c.y(), c.x() - r, c.y());
    star.quadTo(c.x(), c.y(), c.x(), c.y() - r);
    star.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawPath(star);
}

void drawCatBody(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const QPainterPath body = catBodyPath();

    // Subtle breathing motion plus a playful lift when happy.
    const qreal happyLift = (f.mood == Mood::Happy) ? -1.8 : 0.0;
    const qreal breathOffset = -f.breath * 1.35 + happyLift;

    p.save();
    p.translate(0.0, breathOffset);

    // Base coat fill + subtle tone-matched contour rim so even light coats
    // (Cream) on white wallpapers and dark coats (Tuxedo) on dark wallpapers
    // keep a crisp, cozy silhouette.
    const QColor rimColor = (f.theme == CatTheme::Tuxedo)
                                ? withAlpha(pal.bodyLight, 115)
                                : withAlpha(pal.bodyShade, f.theme == CatTheme::Cream ? 135 : 70);
    p.setPen(QPen(rimColor, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(body);

    // Multi-layered plush lighting clipped cleanly to the silhouette:
    //  1. Soft warm crown key-light from upper-left
    //  2. Gentle ambient occlusion along the lower chin/shoulders near the desk
    p.save();
    p.setClipPath(body, Qt::IntersectClip);

    QRadialGradient keyLight(QPointF(108.0, 34.0), 104.0);
    keyLight.setColorAt(0.0, withAlpha(pal.bodyLight, 155));
    keyLight.setColorAt(0.55, withAlpha(pal.body, 0));
    keyLight.setColorAt(1.0, withAlpha(pal.bodyShade, 72));
    p.setBrush(keyLight);
    p.drawRect(body.boundingRect());

    // Gentle desk-edge ambient occlusion grounds the cat behind the table.
    QLinearGradient deskAo(0.0, 82.0, 0.0, 104.0);
    deskAo.setColorAt(0.0, withAlpha(pal.bodyDeep, 0));
    deskAo.setColorAt(1.0, withAlpha(pal.bodyDeep, 64));
    p.setBrush(deskAo);
    p.drawRect(QRectF(50.0, 82.0, 156.0, 26.0));

    // Subtle soft white chest fluff peeking at the lower center above the desk.
    p.setBrush(withAlpha(pal.white, 210));
    p.drawEllipse(QPointF(kHeadX, 105.0), 18.0, 13.5);
    p.restore();

    // --- inner ears with warm depth gradient -------------------------------
    auto drawInnerEar = [&](const QPainterPath &inner, const QPointF &tip, const QPointF &base) {
        QLinearGradient eg(tip.x(), tip.y(), base.x(), base.y());
        eg.setColorAt(0.0, pal.earTop);
        eg.setColorAt(1.0, pal.earBottom);
        p.setPen(Qt::NoPen);
        p.setBrush(eg);
        p.drawPath(inner);
    };
    drawInnerEar(earInnerLeft(), kEarLeftTip, QPointF(102.0, 44.0));
    drawInnerEar(earInnerRight(), kEarRightTip, QPointF(154.0, 44.0));

    // --- centered forehead tabby crown -------------------------------------
    // Three softly tapered, gently curved tabby marks centred on the crown
    // immediately read as a cute kitten (and avoid looking like anime sweat marks).
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.stripe, 3.0, Qt::SolidLine, Qt::RoundCap));
    {
        // Centre stripe
        QPainterPath sMid;
        sMid.moveTo(kHeadX, 20.0);
        sMid.quadTo(kHeadX + 0.5, 28.0, kHeadX, 35.5);
        p.drawPath(sMid);

        // Left flanking stripe
        p.setPen(QPen(pal.stripe, 2.5, Qt::SolidLine, Qt::RoundCap));
        QPainterPath sLeft;
        sLeft.moveTo(kHeadX - 10.5, 22.0);
        sLeft.quadTo(kHeadX - 9.0, 28.0, kHeadX - 7.0, 33.5);
        p.drawPath(sLeft);

        // Right flanking stripe
        QPainterPath sRight;
        sRight.moveTo(kHeadX + 10.5, 22.0);
        sRight.quadTo(kHeadX + 9.0, 28.0, kHeadX + 7.0, 33.5);
        p.drawPath(sRight);
    }

    // --- muzzle -----------------------------------------------------------
    p.setPen(Qt::NoPen);
    // Tiny soft rim shadow underneath the snow-white muzzle.
    p.setBrush(pal.muzzleShadow);
    p.drawEllipse(QPointF(kMouthX, kMouthY + 5.0), 23.6, 12.2);

    p.setBrush(pal.white);
    p.drawEllipse(QPointF(kMouthX, kMouthY + 3.4), 23.5, 12.0);

    // --- soft radial cheek blush ------------------------------------------
    const int blushAlpha = (f.mood == Mood::Happy) ? 200 : 145;
    for (const QPointF &bc : {QPointF(92.0, 84.5), QPointF(164.0, 84.5)}) {
        QRadialGradient bg(bc, 10.5);
        bg.setColorAt(0.0, withAlpha(pal.blush, blushAlpha));
        bg.setColorAt(0.65, withAlpha(pal.blush, blushAlpha / 2));
        bg.setColorAt(1.0, withAlpha(pal.blush, 0));
        p.setBrush(bg);
        p.drawEllipse(bc, 10.5, 6.0);
    }

    // --- delicate cheek whiskers ------------------------------------------
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.whisker, 1.35, Qt::SolidLine, Qt::RoundCap));
    {
        // Left whiskers
        QPainterPath wl1;
        wl1.moveTo(82.0, 79.0);
        wl1.quadTo(75.5, 78.0, 69.5, 76.2);
        p.drawPath(wl1);

        QPainterPath wl2;
        wl2.moveTo(81.5, 84.2);
        wl2.quadTo(75.0, 84.6, 69.0, 85.4);
        p.drawPath(wl2);

        // Right whiskers
        QPainterPath wr1;
        wr1.moveTo(174.0, 79.0);
        wr1.quadTo(180.5, 78.0, 186.5, 76.2);
        p.drawPath(wr1);

        QPainterPath wr2;
        wr2.moveTo(174.5, 84.2);
        wr2.quadTo(181.0, 84.6, 187.0, 85.4);
        p.drawPath(wr2);
    }

    // --- eyes -------------------------------------------------------------
    const bool happy = (f.mood == Mood::Happy);
    const bool wide  = (f.mood == Mood::Surprised || f.mood == Mood::Drag);

    if (happy) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.eye, 2.8, Qt::SolidLine, Qt::RoundCap));
        for (const QPointF &e : {QPointF(kEyeNearX, kEyeNearY), QPointF(kEyeFarX, kEyeFarY)}) {
            QPainterPath arc;
            arc.moveTo(e.x() - 6.0, e.y() + 2.2);
            arc.quadTo(e.x(), e.y() - 6.2, e.x() + 6.0, e.y() + 2.2);
            p.drawPath(arc);
        }
        // Playful little sparkles near the cheeks when patted/happy.
        drawSparkle(p, QPointF(83.0, 62.0), 3.4, QColor(0xFF, 0xDC, 0x8A, 225));
        drawSparkle(p, QPointF(173.5, 64.5), 2.7, QColor(0xFF, 0xDC, 0x8A, 210));
    } else if (f.blink >= 0.78) {
        // Gentle closed-eyelid curve at the peak of a blink.
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.eye, 2.3, Qt::SolidLine, Qt::RoundCap));
        for (const QPointF &e : {QPointF(kEyeNearX, kEyeNearY), QPointF(kEyeFarX, kEyeFarY)}) {
            QPainterPath lid;
            lid.moveTo(e.x() - 5.5, e.y() + 0.5);
            lid.quadTo(e.x(), e.y() + 2.8, e.x() + 5.5, e.y() + 0.5);
            p.drawPath(lid);
        }
    } else {
        const qreal rx = kEyeR * (wide ? 1.24 : 1.0);
        const qreal ry = rx * (1.0 - f.blink * 0.84);

        for (const QPointF &e : {QPointF(kEyeNearX, kEyeNearY), QPointF(kEyeFarX, kEyeFarY)}) {
            QPainterPath irisPath;
            irisPath.addEllipse(e, rx, qMax(1.2, ry));

            p.setPen(Qt::NoPen);
            p.setBrush(pal.eye);
            p.drawPath(irisPath);

            // Soft lower-iris ambient bounce-light crescent gives glossy depth.
            p.save();
            p.setClipPath(irisPath, Qt::IntersectClip);
            p.setBrush(pal.eyeBounce);
            p.drawEllipse(QPointF(e.x() + f.gaze.x() * rx * 0.16,
                                  e.y() + ry * 0.62),
                          rx * 0.72, ry * 0.45);
            p.restore();

            // Primary sparkle catchlight tracking the cursor gaze.
            const qreal hr = qMax(0.7, rx * 0.35);
            const QPointF primary(e.x() - rx * 0.24 + f.gaze.x() * rx * 0.34,
                                  e.y() - ry * 0.30 + f.gaze.y() * ry * 0.32);
            p.setBrush(QColor(0xFF, 0xFF, 0xFF, 245));
            p.drawEllipse(primary, hr, hr * qMax(0.45, ry / rx));

            // Tiny secondary catchlight glint for lively shine.
            if (ry > 3.0) {
                const qreal sr = qMax(0.55, rx * 0.14);
                p.setBrush(QColor(0xFF, 0xFF, 0xFF, 190));
                p.drawEllipse(QPointF(e.x() + rx * 0.30 + f.gaze.x() * rx * 0.18,
                                      e.y() + ry * 0.26 + f.gaze.y() * ry * 0.18),
                              sr, sr);
            }
        }
    }

    // --- nose and mouth ----------------------------------------------------
    // Softly rounded nose shield with a tiny highlight dot.
    QPainterPath nosePath;
    nosePath.moveTo(kMouthX - 3.1, kMouthY - 4.1);
    nosePath.quadTo(kMouthX, kMouthY - 5.2, kMouthX + 3.1, kMouthY - 4.1);
    nosePath.quadTo(kMouthX + 3.4, kMouthY - 2.3, kMouthX, kMouthY - 0.9);
    nosePath.quadTo(kMouthX - 3.4, kMouthY - 2.3, kMouthX - 3.1, kMouthY - 4.1);
    nosePath.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(pal.nose);
    p.drawPath(nosePath);

    p.setBrush(QColor(0xFF, 0xFF, 0xFF, 165));
    p.drawEllipse(QPointF(kMouthX - 0.9, kMouthY - 3.5), 1.0, 0.55);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.eye, 2.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

    if (happy) {
        // Tiny philtrum + bright happy smile.
        p.drawLine(QPointF(kMouthX, kMouthY - 0.9), QPointF(kMouthX, kMouthY + 0.5));
        QPainterPath smile;
        smile.moveTo(kMouthX - 5.4, kMouthY - 0.3);
        smile.quadTo(kMouthX, kMouthY + 6.0, kMouthX + 5.4, kMouthY - 0.3);
        p.drawPath(smile);
    } else if (f.mood == Mood::Surprised) {
        p.setBrush(withAlpha(pal.blush, 150));
        p.drawEllipse(QPointF(kMouthX, kMouthY + 2.2), 2.5, 3.1);
    } else {
        // Delicate philtrum joining nose to smooth omega cat mouth.
        p.drawLine(QPointF(kMouthX, kMouthY - 0.9), QPointF(kMouthX, kMouthY + 1.0));
        QPainterPath w;
        w.moveTo(kMouthX - 5.0, kMouthY + 0.1);
        w.cubicTo(kMouthX - 3.3, kMouthY + 4.0, kMouthX - 1.2, kMouthY + 4.0, kMouthX, kMouthY + 1.0);
        w.cubicTo(kMouthX + 1.2, kMouthY + 4.0, kMouthX + 3.3, kMouthY + 4.0, kMouthX + 5.0, kMouthY + 0.1);
        p.drawPath(w);
    }

    p.restore();
}

// ---------------------------------------------------------------------------
// Paws
//
// Drawn in canvas space so perspective never skews them into distorted ovals.
// ---------------------------------------------------------------------------

void drawPaw(QPainter &p, const QPointF &c, qreal press, const Palette &pal,
             qreal scale = 1.0)
{
    // Pressing lets the paw drop and gently cushion outward on the keycap.
    const QPointF at(c.x(), c.y() + press * 1.7 * scale);
    const qreal rx = 9.0 * scale * (1.0 + press * 0.08);
    const qreal ry = 8.4 * scale * (1.0 + press * 0.05);

    // Contact shadow tightens and deepens as the paw touches down.
    p.setPen(Qt::NoPen);
    const qreal shadowDy = (2.8 - press * 1.1) * scale;
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, int(34 + press * 20.0)));
    p.drawEllipse(QPointF(at.x() + 0.5 * scale, at.y() + shadowDy),
                  rx * (1.04 - press * 0.04), ry * 0.92);

    // Plush 3-stop spherical shading matches the cat's head lighting.
    QRadialGradient pawGrad(QPointF(at.x() - rx * 0.28, at.y() - ry * 0.30), rx * 1.45);
    pawGrad.setColorAt(0.0, pal.bodyLight);
    pawGrad.setColorAt(0.55, pal.body);
    pawGrad.setColorAt(1.0, pal.bodyShade);
    p.setPen(QPen(withAlpha(pal.bodyShade, 95), 0.75 * scale));
    p.setBrush(pawGrad);
    p.drawEllipse(at, rx, ry);
    p.setPen(Qt::NoPen);

    // Subtle soft cushion sheen on the top-left of the paw.
    p.setBrush(withAlpha(pal.white, 68));
    p.drawEllipse(QPointF(at.x() - rx * 0.24, at.y() - ry * 0.30),
                  rx * 0.40, ry * 0.24);

    // Two gently curved toe creases fanning toward the fingertips.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(withAlpha(pal.bodyDeep, 105), 1.35 * scale, Qt::SolidLine, Qt::RoundCap));

    QPainterPath toeL;
    toeL.moveTo(at.x() - rx * 0.15, at.y() - ry * 0.02);
    toeL.quadTo(at.x() - rx * 0.30, at.y() + ry * 0.28,
                at.x() - rx * 0.38, at.y() + ry * 0.58);
    p.drawPath(toeL);

    QPainterPath toeR;
    toeR.moveTo(at.x() + rx * 0.15, at.y() - ry * 0.02);
    toeR.quadTo(at.x() + rx * 0.30, at.y() + ry * 0.28,
                at.x() + rx * 0.38, at.y() + ry * 0.58);
    p.drawPath(toeR);
}

// ---------------------------------------------------------------------------
// Speech bubble
// ---------------------------------------------------------------------------

void drawBubble(QPainter &p, const PetFrame &f, const Palette &pal)
{
    QFont font;
    font.setPixelSize(f.bubble.size() > 8 ? 8 : 9);
    font.setBold(true);

    const QFontMetricsF fm(font);
    const QString text = fm.elidedText(f.bubble, Qt::ElideRight, 72.0);
    const qreal textW = qMin(fm.horizontalAdvance(text), 72.0);
    const qreal w = qBound(34.0, textW + 15.0, 82.0);
    const qreal h = 18.5;
    const qreal r = h * 0.5;

    const qreal x = kCanvasW - w - 3.5;
    const qreal y = 5.0;

    // Single seamless contour (pill + smooth curved tail pointing toward the cat).
    QPainterPath bubble;
    bubble.moveTo(x + r, y);
    bubble.lineTo(x + w - r, y);
    bubble.arcTo(QRectF(x + w - h, y, h, h), 90.0, -180.0);
    bubble.lineTo(x + r, y + h);
    bubble.arcTo(QRectF(x, y, h, h), 270.0, -45.0);
    // Smooth curved pointer tail on lower-left facing the cat's ear.
    bubble.quadTo(x - 3.8, y + h * 0.88, x - 6.2, y + h * 0.74);
    bubble.quadTo(x - 2.0, y + h * 0.62, x, y + h * 0.52);
    bubble.arcTo(QRectF(x, y, h, h), 180.0, -90.0);
    bubble.closeSubpath();

    const int alpha = qBound(0, qRound(246.0 * f.bubbleOpacity), 255);

    // Soft floating drop shadow.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x1B, 0x2B, 0x3E, qRound(34.0 * f.bubbleOpacity)));
    p.drawPath(bubble.translated(0.0, 2.0));

    // Frosted snow-white pill fill with subtle bottom tint.
    QLinearGradient fill(x, y, x, y + h);
    fill.setColorAt(0.0, QColor(0xFF, 0xFF, 0xFF, alpha));
    fill.setColorAt(1.0, QColor(0xF3, 0xF7, 0xFD, alpha));
    p.setBrush(fill);
    p.setPen(QPen(withAlpha(pal.bubbleBorder, qRound(150.0 * f.bubbleOpacity)), 1.05));
    p.drawPath(bubble);

    p.setPen(withAlpha(pal.bubbleText, alpha));
    p.setFont(font);
    p.drawText(QRectF(x, y - 0.2, w, h), Qt::AlignCenter, text);
}

void drawDeskEdge(QPainter &p, const Palette &pal)
{
    // Soft feathered horizon line + whisper-light shadow band just underneath so
    // the scene sits cleanly on both light and dark wallpapers without creating
    // an opaque veil over the desktop.
    QLinearGradient edge(kEdgeLx, kEdgeLy, kEdgeRx, kEdgeRy);
    edge.setColorAt(0.0, withAlpha(pal.bubbleBorder, 0));
    edge.setColorAt(0.16, withAlpha(pal.bubbleBorder, 64));
    edge.setColorAt(0.50, withAlpha(pal.bubbleBorder, 82));
    edge.setColorAt(0.84, withAlpha(pal.bubbleBorder, 64));
    edge.setColorAt(1.0, withAlpha(pal.bubbleBorder, 0));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QBrush(edge), 1.25));
    p.drawLine(QPointF(kEdgeLx, kEdgeLy), QPointF(kEdgeRx, kEdgeRy));

    // Crisp luminous highlight hairline directly above the desk edge (visible on dark desktops).
    QLinearGradient rim(kEdgeLx, kEdgeLy - 1.0, kEdgeRx, kEdgeRy - 1.0);
    rim.setColorAt(0.0, QColor(0xFF, 0xFF, 0xFF, 0));
    rim.setColorAt(0.20, QColor(0xFF, 0xFF, 0xFF, 68));
    rim.setColorAt(0.80, QColor(0xFF, 0xFF, 0xFF, 68));
    rim.setColorAt(1.0, QColor(0xFF, 0xFF, 0xFF, 0));
    p.setPen(QPen(QBrush(rim), 0.75));
    p.drawLine(QPointF(kEdgeLx, kEdgeLy - 1.0), QPointF(kEdgeRx, kEdgeRy - 1.0));
}

} // namespace

// ---------------------------------------------------------------------------
// Public surface
// ---------------------------------------------------------------------------

QColor PetRenderer::themeBodyColor(CatTheme theme)
{
    switch (theme) {
    case CatTheme::Ginger: return QColor(0xF0, 0xA2, 0x60);
    case CatTheme::Tuxedo: return QColor(0x3C, 0x47, 0x59);
    case CatTheme::Cream:  return QColor(0xF2, 0xEC, 0xE4);
    case CatTheme::Blue:
    default:               return QColor(0x78, 0xA8, 0xE6);
    }
}

QSize PetRenderer::canvasUnits()
{
    return QSize(int(kCanvasW), int(kCanvasH));
}

bool PetRenderer::hasKey(KeyboardStyle style, quint32 vk)
{
    return keyCentreMap(style).contains(vk);
}

QPointF PetRenderer::keyCentre(KeyboardStyle style, quint32 vk)
{
    return keyCentreMap(style).value(vk, leftPawRestPosition(style));
}

QPointF PetRenderer::leftPawRestPosition(KeyboardStyle style)
{
    // The compact board rests on W; wider boards keep the familiar home-row F.
    const quint32 home = style == KeyboardStyle::Wasd ? 0x57 : 0x46;
    return keyCentreMap(style).value(home, QPointF(2.75 * kKeyPitch, 1.5 * kKeyPitch));
}

QRectF PetRenderer::mouseTravelRect()
{
    // The area the mouse's *centre* may occupy, in pad space.  The window maps
    // the real cursor's normalised screen position onto this.
    const qreal halfW = kMouseW / 2.0 + kPadMargin;
    const qreal halfH = kMouseH / 2.0 + kPadMargin;
    return QRectF(halfW, halfH, kPadW - halfW * 2.0, kPadH - halfH * 2.0);
}

QPointF PetRenderer::mouseRestPosition()
{
    return mouseTravelRect().center();
}

void PetRenderer::render(QPainter &painter, const QSize &size, const PetFrame &frame)
{
    if (size.width() <= 0 || size.height() <= 0)
        return;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const qreal scale = qMin(size.width() / kCanvasW, size.height() / kCanvasH);
    painter.translate((size.width() - kCanvasW * scale) / 2.0,
                      (size.height() - kCanvasH * scale) / 2.0);
    painter.scale(scale, scale);

    const Palette pal(frame.theme, frame.body);

    // --- 1. desk edge ------------------------------------------------------
    drawDeskEdge(painter, pal);

    // --- 2. hardware on the desk ------------------------------------------
    painter.save();
    painter.setWorldTransform(padTransform(), true);
    drawMousePad(painter, pal);
    drawMouse(painter, frame, pal, frame.mousePos);
    painter.restore();

    painter.save();
    painter.setWorldTransform(boardTransform(frame.keyboardStyle), true);
    drawKeyboard(painter, frame, pal);
    painter.restore();

    // --- 3. where the paws land, in canvas space ---------------------------
    const QPointF keyPawAt = boardTransform(frame.keyboardStyle).map(frame.leftPaw);
    const QPointF mousePawAt = padTransform().map(frame.mousePos);

    // --- 4. the cat --------------------------------------------------------
    {
        // Clipped to above the desk edge: without this the body shows through
        // the gaps between the pad and the keyboard.
        QPainterPath above;
        above.moveTo(kEdgeLx, kEdgeLy - 600.0);
        above.lineTo(kEdgeRx, kEdgeRy - 600.0);
        above.lineTo(kEdgeRx, kEdgeRy + 2.0);
        above.lineTo(kEdgeLx, kEdgeLy + 2.0);
        above.closeSubpath();

        painter.save();
        painter.setClipPath(above);
        drawCatBody(painter, frame, pal);
        painter.restore();
    }

    // --- 5. paws on top of everything --------------------------------------
    drawPaw(painter, keyPawAt, frame.leftPawPress, pal, 1.20);
    drawPaw(painter, mousePawAt, frame.rightPawPress, pal, 1.15);

    if (frame.bubbleOpacity > 0.01 && !frame.bubble.isEmpty())
        drawBubble(painter, frame, pal);

    painter.restore();
}

QIcon PetRenderer::makeIcon(int size, CatTheme theme)
{
    if (size < 8)
        size = 8;

    // The icon is the cat on its own, not a crop of the scene.  At 16 px the
    // keyboard and the pad are unreadable smudges, and cropping the scene would
    // also slice the cat's chin off at the desk edge -- an icon is supposed to
    // read as one thing.
    constexpr qreal kBox = 156.0; // square, in canvas units
    constexpr qreal kBoxX = 50.0;
    constexpr qreal kBoxY = 0.0;

    const int factor = 4;
    const int big = size * factor;

    QPixmap pixmap(big, big);
    pixmap.fill(Qt::transparent);
    {
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing, true);

        const qreal scale = big / kBox;
        p.scale(scale, scale);
        p.translate(-kBoxX, -kBoxY);

        PetFrame frame;
        frame.time = 0.0;
        frame.theme = theme;
        frame.body = themeBodyColor(theme);
        drawCatBody(p, frame, Palette(frame.theme, frame.body));
    }

    return QIcon(pixmap);
}

} // namespace pet
