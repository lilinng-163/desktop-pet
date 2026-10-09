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

// Small white triangles inside the ears, inset towards each ear's centroid.
QPainterPath innerEarOf(const QPolygonF &tri)
{
    const QPointF a = tri.at(0), b = tri.at(1), c = tri.at(2);
    const QPointF mid((a.x() + b.x() + c.x()) / 3.0, (a.y() + b.y() + c.y()) / 3.0);
    auto shrink = [&mid](const QPointF &q, qreal t) { return q + (mid - q) * t; };

    QPolygonF inner;
    inner << shrink(a, 0.36) << shrink(b, 0.30) << shrink(c, 0.36);
    QPainterPath path;
    path.addPolygon(inner);
    path.closeSubpath();
    return path;
}

// The camera is square on to the cat -- we are sitting opposite it -- so the
// skull is a plain round ellipse rather than a foreshortened one, and the face
// sits in the middle of it.  Trying to draw the cat for an angled camera while
// the desk was drawn for a level one is what made the two halves of this scene
// look like they came from different pictures.
//
// The silhouette is assembled from primitives and merged with a path union
// rather than hand-written as one bezier chain: a union cannot produce a lumpy
// loaf with spikes on it, and the merged outline is a single clean contour.
constexpr qreal kHeadX  = 128.0;
constexpr qreal kHeadY  = 68.0;
constexpr qreal kHeadRx = 58.0;
constexpr qreal kHeadRy = 54.0;

const QPolygonF &earLeftTriangle()
{
    static const QPolygonF tri{QPointF(76.0, 46.0), QPointF(91.0, 4.0), QPointF(125.0, 30.0)};
    return tri;
}

const QPolygonF &earRightTriangle()
{
    static const QPolygonF tri{QPointF(180.0, 48.0), QPointF(165.0, 7.0), QPointF(131.0, 30.0)};
    return tri;
}

QPainterPath earInnerLeft()  { static const QPainterPath q = innerEarOf(earLeftTriangle());  return q; }
QPainterPath earInnerRight() { static const QPainterPath q = innerEarOf(earRightTriangle()); return q; }

QPainterPath catBodyPath()
{
    QPainterPath head;
    head.addEllipse(QPointF(kHeadX, kHeadY), kHeadRx, kHeadRy);

    // Ears, mirrored about the head's centre line with the near one a shade
    // larger, so the cat is square on without being a symmetric stamp.
    QPainterPath earLeft;
    earLeft.addPolygon(earLeftTriangle());
    QPainterPath earRight;
    earRight.addPolygon(earRightTriangle());

    QPainterPath shoulders;
       // Narrow enough that the outline flows out of the head instead of
    // turning into one wide slab with a face on it.
    shoulders.addEllipse(QPointF(kHeadX, 134.0), 78.0, 46.0);

    return head.united(earLeft).united(earRight).united(shoulders);
}

// Face, centred on the skull.
constexpr qreal kEyeNearX = 105.0;
constexpr qreal kEyeNearY = 72.0;
constexpr qreal kEyeFarX  = 151.0;
constexpr qreal kEyeFarY  = 72.0;
constexpr qreal kEyeR     = 6.1;

constexpr qreal kMouthX = 128.0;
constexpr qreal kMouthY = 84.0;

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

struct Palette {
    // The cat is blue and white.  With the outlines gone the colours are doing
    // all the work, so every shape has to be a clearly different value from
    // whatever it sits on -- which is why the keys are pure white, the chassis
    // a solid grey, and the paws blue rather than the white they would be on a
    // real cat.
    QColor body;
    QColor bodyShade;
    QColor bodyLight;
    QColor white;
    QColor ear;
    QColor blush;
    QColor stripe;
    QColor eye;
    QColor accent;
    QColor accentShade;

    QColor plate;
    QColor cap;
    QColor capPress;
    QColor capPressWall;
    QColor capWall;
    QColor legend;
    QColor legendPress;
    QColor pad;
    QColor padStitch;

    explicit Palette(const QColor &base)
        : body(base)
        , bodyShade(shade(base, -44))
        , bodyLight(shade(base, 22))
        , white(QColor(0xF7, 0xFA, 0xFF))
        , ear(QColor(0xFF, 0xD0, 0xC2))
        , blush(QColor(0xFF, 0xAD, 0xB5, 190))
        , stripe(shade(base, -52))
        , eye(QColor(0x24, 0x38, 0x4C))
        , accent(QColor(0xFF, 0x9B, 0x70))
        , accentShade(QColor(0xD9, 0x6F, 0x4B))
        , plate(QColor(0xC3, 0xC8, 0xD3))
        , cap(QColor(0xFB, 0xFC, 0xFE))
        , capPress(accent)
        , capPressWall(accentShade)
        , capWall(QColor(0xAC, 0xB2, 0xBE))
        , legend(QColor(0x3B, 0x46, 0x57))
        , legendPress(QColor(0xFF, 0xFF, 0xFF))
        , pad(QColor(0xB9, 0xC3, 0xD1))
        , padStitch(QColor(0x8D, 0x9A, 0xAC))
    {
    }
};

// Draws `face` with a faked extrusion of `depth` towards the viewer, which in
// the local spaces used here is +y.
void drawExtruded(QPainter &p, const QPainterPath &face, qreal depth,
                  const QColor &faceColor, const QColor &wallColor)
{
    p.setPen(Qt::NoPen);
    if (depth > 0.01) {
        p.setBrush(wallColor);
        p.drawPath(face.translated(0.0, depth));
    }
    p.setBrush(faceColor);
    p.drawPath(face);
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
    QPainterPath plate;
    plate.addRoundedRect(QRectF(-1.7, -1.7,
                                boardWidth(view) + 3.4,
                                boardHeight(view) + 3.4), 3.0, 3.0);

    // A small cast shadow anchors the keyboard to the desk without outlining
    // every key.  It deliberately follows the keyboard's own perspective.
    QColor shadow(0x24, 0x38, 0x4C, 44);
    p.setPen(Qt::NoPen);
    p.setBrush(shadow);
    p.drawPath(plate.translated(0.0, 5.0));
    drawExtruded(p, plate, 3.0, pal.plate, pal.capWall);

    QFont font;
    font.setBold(true);

    for (const KeyCap &cap : *view.caps) {
        const QRectF r = capRect(cap);
        const bool down = (cap.vk != 0) && f.pressedKeys.contains(cap.vk);

        const QRectF face = down ? r.translated(0.0, kKeyDepth) : r;
        const qreal depth = down ? 0.0 : kKeyDepth;

        QPainterPath shape;
        shape.addRoundedRect(face, 1.2, 1.2);
        drawExtruded(p, shape, depth,
                     down ? pal.capPress : pal.cap,
                     down ? pal.capPressWall : pal.capWall);

        const QString legend = keyLegend(cap);
        if (legend.isEmpty())
            continue;

        qreal size = (legend.size() == 1) ? 4.4 : 3.2;
        if (cap.w >= 1.4)
            size = 3.0;
        if (cap.w >= 2.0)
            size = 2.6;

        font.setPixelSize(qMax(2, qRound(size)));
        p.setFont(font);

        const QFontMetricsF fm(font);
        const qreal advance = fm.horizontalAdvance(legend);
        if (advance > face.width() - 1.0 && advance > 0.0) {
            font.setPixelSize(qMax(2, int(font.pixelSize() * (face.width() - 1.0) / advance)));
            p.setFont(font);
        }

        p.setPen(down ? pal.legendPress : pal.legend);
        p.drawText(face, Qt::AlignCenter, legend);
    }
}

// ---------------------------------------------------------------------------
// Mouse pad and mouse
// ---------------------------------------------------------------------------

void drawMousePad(QPainter &p, const Palette &pal)
{
    QPainterPath face;
    face.addRoundedRect(QRectF(0.0, 0.0, kPadW, kPadH), 5.0, 5.0);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x24, 0x38, 0x4C, 38));
    p.drawPath(face.translated(0.0, 4.6));
    drawExtruded(p, face, 2.6, pal.pad, pal.padStitch);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.padStitch, 0.9, Qt::DotLine));
    p.drawRoundedRect(QRectF(0.0, 0.0, kPadW, kPadH).adjusted(3.0, 3.0, -3.0, -3.0),
                      3.2, 3.2);
}

// The dome and the buttons are the *front* of a mouse, and the front faces away
// from whoever is using it -- and the user here is the cat, sitting on the far
// side of the desk.  So the button end has to be the one nearest us, not the
// one nearest the cat.  Drawing it the other way round put the mouse's back to
// the viewer.
QPainterPath mouseBodyPath(const QPointF &c)
{
    const QRectF r(c.x() - kMouseW / 2.0, c.y() - kMouseH / 2.0, kMouseW, kMouseH);
    const qreal x0 = r.left();
    const qreal x1 = r.right();
    const qreal y0 = r.top();     // the palm end, towards the cat
    const qreal y1 = r.bottom();  // the button end, towards us
    const qreal rb = r.width() * 0.36; // smaller radius at the palm end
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

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x24, 0x38, 0x4C, 48));
    p.drawPath(body.translated(0.0, kMouseDepth + 1.2));
    drawExtruded(p, body, kMouseDepth, pal.cap, pal.capWall);

    const qreal wheelHalfW = 2.1;
    const qreal buttonH = kMouseH * 0.44;
    const qreal cx = box.center().x();

    const QRectF leftCap(box.left(), box.bottom() - buttonH,
                         cx - wheelHalfW - box.left(), buttonH);
    const QRectF rightCap(cx + wheelHalfW, box.bottom() - buttonH,
                          box.right() - cx - wheelHalfW, buttonH);

    p.save();
    p.setClipPath(body, Qt::IntersectClip);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.cap);
    p.drawRect(leftCap);
    p.drawRect(rightCap);
    p.setBrush(pal.capPress);
    if (f.mouseButtons[MBtnLeft])
        p.drawRect(leftCap);
    if (f.mouseButtons[MBtnRight])
        p.drawRect(rightCap);
    p.restore();

    p.setPen(Qt::NoPen);
    p.setBrush(Qt::NoBrush);
    p.drawRect(leftCap);
    p.drawRect(rightCap);

    const QRectF wheel(cx - wheelHalfW, box.bottom() - buttonH + 2.6, wheelHalfW * 2.0, 7.6);
    p.setPen(Qt::NoPen);
    p.setBrush(f.mouseButtons[MBtnMiddle] ? pal.capPress : pal.capWall);
    p.drawRoundedRect(wheel, 1.6, 1.6);

    p.setPen(Qt::NoPen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(body);
}

// ---------------------------------------------------------------------------
// Cat
// ---------------------------------------------------------------------------

void drawCatBody(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const QPainterPath body = catBodyPath();

    p.setPen(Qt::NoPen);
    p.setBrush(pal.body);
    p.drawPath(body);

    // One broad light pass gives the otherwise flat silhouette volume while
    // preserving the clean, outline-free Bongo Cat language.
    p.save();
    p.setClipPath(body, Qt::IntersectClip);
    QRadialGradient light(QPointF(104.0, 38.0), 96.0);
    light.setColorAt(0.0, QColor(pal.bodyLight.red(), pal.bodyLight.green(),
                                pal.bodyLight.blue(), 118));
    light.setColorAt(0.68, QColor(pal.body.red(), pal.body.green(), pal.body.blue(), 12));
    light.setColorAt(1.0, QColor(pal.bodyShade.red(), pal.bodyShade.green(),
                                pal.bodyShade.blue(), 58));
    p.setBrush(light);
    p.drawRect(body.boundingRect());
    p.restore();

    // Warm inner ears are the only large warm area on the face.  They make the
    // silhouette friendlier without adding another decorative object.
    p.setBrush(pal.ear);
    p.drawPath(earInnerLeft());
    p.drawPath(earInnerRight());

    // --- muzzle -----------------------------------------------------------
    p.setPen(Qt::NoPen);
    p.setBrush(pal.white);
    p.drawEllipse(QPointF(kMouthX, kMouthY + 3.5), 24.0, 12.5);

    // Soft cheek colour stays outside the white muzzle, so it remains legible
    // at the smallest adaptive size instead of turning the mouth into a blur.
    p.setBrush(pal.blush);
    p.drawEllipse(QPointF(94.0, 85.0), 7.0, 3.6);
    p.drawEllipse(QPointF(162.0, 85.0), 7.0, 3.6);

    // --- forehead stripes --------------------------------------------------
    // Short, slightly fanning marks.  They are the cheapest way to make an
    // orange blob read as a cat rather than as a loaf with ears.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.stripe, 2.6, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 3; ++i) {
        const qreal x = 142.0 + i * 11.0;
        p.drawLine(QPointF(x, 38.0 + i * 3.0), QPointF(x + 8.0, 52.0 + i * 3.0));
    }

    // --- eyes -------------------------------------------------------------
    const bool happy = (f.mood == Mood::Happy);
    const bool wide = (f.mood == Mood::Surprised || f.mood == Mood::Drag);

    if (happy) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.eye, 2.6, Qt::SolidLine, Qt::RoundCap));
        for (const QPointF &e : {QPointF(kEyeNearX, kEyeNearY), QPointF(kEyeFarX, kEyeFarY)}) {
            QPainterPath arc;
            arc.moveTo(e.x() - 5.5, e.y() + 2.0);
            arc.quadTo(e.x(), e.y() - 5.5, e.x() + 5.5, e.y() + 2.0);
            p.drawPath(arc);
        }
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.eye);
        for (const QPointF &e : {QPointF(kEyeNearX, kEyeNearY), QPointF(kEyeFarX, kEyeFarY)}) {
            const qreal r = kEyeR * (wide ? 1.35 : 1.0) * (1.0 - f.blink * 0.85);
            p.drawEllipse(e, r, qMax(0.7, r));

            p.setBrush(QColor(0xFF, 0xFF, 0xFF, 235));
            const qreal hr = qMax(0.6, r * 0.36);
            p.drawEllipse(QPointF(e.x() - r * 0.24 + f.gaze.x() * r * 0.35,
                                  e.y() - r * 0.32 + f.gaze.y() * r * 0.35), hr, hr);
            p.setBrush(pal.eye);
        }
    }

    // --- nose and mouth ----------------------------------------------------
    p.setPen(Qt::NoPen);
    p.setBrush(pal.accent);
    QPolygonF nose;
    nose << QPointF(kMouthX - 3.0, kMouthY - 4.0)
         << QPointF(kMouthX + 3.0, kMouthY - 4.0)
         << QPointF(kMouthX, kMouthY - 1.2);
    p.drawPolygon(nose);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.eye, 2.2, Qt::SolidLine, Qt::RoundCap));

    if (happy) {
        QPainterPath smile;
        smile.moveTo(kMouthX - 5.0, kMouthY - 1.0);
        smile.quadTo(kMouthX, kMouthY + 5.5, kMouthX + 5.0, kMouthY - 1.0);
        p.drawPath(smile);
    } else if (f.mood == Mood::Surprised) {
        p.drawEllipse(QPointF(kMouthX, kMouthY + 1.0), 2.2, 2.9);
    } else {
        QPainterPath w;
        w.moveTo(kMouthX - 4.6, kMouthY - 0.5);
        w.cubicTo(kMouthX - 3.0, kMouthY + 3.6, kMouthX - 1.2, kMouthY + 3.6, kMouthX, kMouthY + 0.9);
        w.cubicTo(kMouthX + 1.2, kMouthY + 3.6, kMouthX + 3.0, kMouthY + 3.6, kMouthX + 4.6, kMouthY - 0.5);
        p.drawPath(w);
    }
}

// ---------------------------------------------------------------------------
// Limbs and paws
//
// Both are drawn in canvas space.  Drawing them inside the projected spaces
// turned them into skewed ellipses and S-bent tubes, which is exactly the
// "twisted hands" that a projected paw is always going to look like.
// ---------------------------------------------------------------------------

// There are deliberately no arms.  Arms between a body this far up the frame
// and paws down on the desk can only be drawn as tubes, and tubes read as
// disjointed no matter how they are tapered -- the head and the hands stop
// looking like one creature.  Showing just the paw on the key is what the
// reference overlays do, and it needs no anatomy to justify itself.

// The paws keep the plain circular silhouette -- that is what reads as a paw at
// this size -- and get their detail from faint creases between the toes.
//
// The pads are deliberately NOT drawn.  A paw pressing a key shows the back of
// the paw; showing the pads would mean we are looking at the underside of a
// hand that is pushing down, which is not a thing hands do.
void drawPaw(QPainter &p, const QPointF &c, qreal press, const Palette &pal,
             qreal scale = 1.0)
{
    // Pressing lets it drop and spread a touch, which is what sells the "hit
    // the key" motion.
    const QPointF at(c.x(), c.y() + press * 1.5 * scale);
    const qreal r = 8.6 * scale * (1.0 + press * 0.07);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x24, 0x38, 0x4C, int(42 - press * 12.0)));
    p.drawEllipse(QPointF(at.x() + 0.8 * scale, at.y() + 2.5 * scale),
                  r * 1.02, r * 0.94);
    p.setBrush(pal.body);
    p.drawEllipse(at, r, r);

    // A quiet highlight makes the paw feel like part of the same softly lit
    // body instead of a flat blue token placed over the keyboard.
    p.setBrush(QColor(pal.bodyLight.red(), pal.bodyLight.green(),
                      pal.bodyLight.blue(), 76));
    p.drawEllipse(QPointF(at.x() - r * 0.22, at.y() - r * 0.28),
                  r * 0.46, r * 0.30);

    // Two creases dividing the front of the paw into three toes.  Faint enough
    // to read as form rather than as lines.
    QColor crease = pal.bodyShade;
    crease.setAlpha(72);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(crease, 1.4, Qt::SolidLine, Qt::RoundCap));
    // They fan outwards towards the front; converging instead made the paw look
    // like it had a letter V stamped on it.
    p.drawLine(QPointF(at.x() - r * 0.15, at.y() - r * 0.04),
               QPointF(at.x() - r * 0.40, at.y() + r * 0.56));
    p.drawLine(QPointF(at.x() + r * 0.15, at.y() - r * 0.04),
               QPointF(at.x() + r * 0.40, at.y() + r * 0.56));
}

// ---------------------------------------------------------------------------
// Speech bubble
// ---------------------------------------------------------------------------

void drawBubble(QPainter &p, const PetFrame &f)
{
    QFont font;
    font.setPixelSize(9);

    const QFontMetricsF fm(font);
    const QString text = fm.elidedText(f.bubble, Qt::ElideRight, 70.0);
    const qreal textW = qMin(fm.horizontalAdvance(text), 70.0);
    const qreal w = qBound(24.0, textW + 10.0, 78.0);
    const qreal h = 16.0;

    const qreal x = kCanvasW - w - 6.0;
    const qreal y = 6.0;

    QPainterPath box;
    box.addRoundedRect(QRectF(x, y, w, h), 5.0, 5.0);

    QPainterPath tail;
    tail.moveTo(x + 1.0, y + h * 0.28);
    tail.lineTo(x + 1.0, y + h * 0.84);
    tail.lineTo(x - 8.0, y + h * 0.56);
    tail.closeSubpath();

    const int alpha = int(242.0 * f.bubbleOpacity);
    p.setPen(QPen(QColor(0x4C, 0x79, 0xB5, alpha), 1.1));
    p.setBrush(QColor(0xFF, 0xFF, 0xFF, alpha));
    p.drawPath(box.united(tail));

    p.setPen(QColor(0x24, 0x38, 0x4C, alpha));
    p.setFont(font);
    p.drawText(QRectF(x, y, w, h), Qt::AlignCenter, text);
}

void drawDeskEdge(QPainter &p)
{
    // Keep the window genuinely transparent below the cat.  One quiet edge is
    // enough to explain the shared perspective; a translucent plane here
    // reads as a white film on top of the user's wallpaper.
    QLinearGradient edge(kEdgeLx, kEdgeLy, kEdgeRx, kEdgeRy);
    edge.setColorAt(0.0, QColor(0x4C, 0x79, 0xB5, 0));
    edge.setColorAt(0.18, QColor(0x4C, 0x79, 0xB5, 54));
    edge.setColorAt(0.82, QColor(0x4C, 0x79, 0xB5, 54));
    edge.setColorAt(1.0, QColor(0x4C, 0x79, 0xB5, 0));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QBrush(edge), 1.15));
    p.drawLine(QPointF(kEdgeLx, kEdgeLy), QPointF(kEdgeRx, kEdgeRy));
}

} // namespace

// ---------------------------------------------------------------------------
// Public surface
// ---------------------------------------------------------------------------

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

    const Palette pal(frame.body);

    // --- 1. desk edge ------------------------------------------------------
    drawDeskEdge(painter);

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
        drawBubble(painter, frame);

    painter.restore();
}

QIcon PetRenderer::makeIcon(int size)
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
        drawCatBody(p, frame, Palette(frame.body));
    }

    return QIcon(pixmap);
}

} // namespace pet
