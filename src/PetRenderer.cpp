#include "PetRenderer.h"

#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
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
constexpr qreal kCanvasH = 168.0;

// ---------------------------------------------------------------------------
// The desk
//
// One plane, one transform.  The keyboard and the pad are rectangles placed in
// this space, which is what makes them line up: two objects sharing a plane
// cannot disagree about depth, whereas two hand-tuned quads always eventually
// will.
// ---------------------------------------------------------------------------

constexpr qreal kDeskW = 210.0;
constexpr qreal kDeskH = 48.0;

QTransform deskTransform()
{
    static const QTransform transform = [] {
        const QPolygonF src{QPointF(0.0, 0.0), QPointF(kDeskW, 0.0),
                            QPointF(kDeskW, kDeskH), QPointF(0.0, kDeskH)};
        const QPolygonF dst{QPointF(30.0, 88.0), QPointF(248.0, 72.0),
                            QPointF(260.0, 116.0), QPointF(14.0, 132.0)};
        QTransform t;
        QTransform::quadToQuad(src, dst, t);
        return t;
    }();
    return transform;
}

// The desk's back edge, extended past the plane so it crosses the whole frame.
constexpr qreal kEdgeLx = -10.0;
constexpr qreal kEdgeLy = 90.9;
constexpr qreal kEdgeRx = 280.0;
constexpr qreal kEdgeRy = 69.6;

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

constexpr qreal kBoardW = kBoardUnits * kKeyPitch - kKeyGap;
constexpr qreal kBoardH = kRowCount * kKeyPitch - kKeyGap;

// Where the keyboard sits on the desk.
constexpr qreal kKbX = 72.0;
constexpr qreal kKbY = 4.0;
constexpr qreal kKbW = 134.0;
constexpr qreal kKbH = 39.0;

QTransform boardTransform()
{
    static const QTransform transform = [] {
        QTransform place;
        // A 180 degree turn about the board's centre: board (0,0), the typist's
        // Esc corner, arrives at the desk's near-right.
        place.translate(kKbX + kKbW, kKbY + kKbH);
        place.rotate(180.0);
        place.scale(kKbW / kBoardW, kKbH / kBoardH);
        // Qt composes row-vectors: `a * b` applies a first.  The board has to
        // reach desk space before the desk reaches the canvas, so the desk
        // transform goes on the right.
        return place * deskTransform();
    }();
    return transform;
}

// ---------------------------------------------------------------------------
// Mouse pad
// ---------------------------------------------------------------------------

// Pad space, and where it sits on the desk.  Its depth band matches the
// keyboard's, so the two read as sitting side by side on the same table.
constexpr qreal kPadW = 90.0;
constexpr qreal kPadH = 42.0;

constexpr qreal kPadX = 3.0;
constexpr qreal kPadY = 6.0;
constexpr qreal kPadDw = 62.0;
constexpr qreal kPadDh = 37.0;

constexpr qreal kMouseW = 22.0;
constexpr qreal kMouseH = 26.0;
constexpr qreal kMouseDepth = 4.0;
constexpr qreal kPadMargin = 2.5;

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

constexpr qreal kCatCx = 124.0;  // centre of the *face*
constexpr qreal kCatCy = 56.0;

constexpr qreal kEyeR = 3.7;

// Where the limbs leave the body.  These sit just inside the body's lower
// contour, above the desk edge, so the clipped body paints over the top of each
// limb -- the arm then reads as growing out of the cat rather than as a tube
// hanging underneath a blob.
const QPointF kShoulderKey(154.0, 70.0);
const QPointF kShoulderMouse(86.0, 76.0);

// One closed outline.  The ears are cut into the top edge rather than stuck on
// as separate triangles -- that is what makes it read as the character instead
// of as a circle with shapes on it.
QPainterPath catBodyPath()
{
    QPainterPath p;
    p.moveTo(46.0, 112.0);

    p.cubicTo(42.0, 62.0, 72.0, 34.0, 100.0, 28.0);
    p.lineTo(113.0, 10.0);   // near ear
    p.lineTo(125.0, 27.0);
    p.cubicTo(133.0, 30.0, 141.0, 29.0, 147.0, 22.0);
    p.lineTo(162.0, 4.0);    // far ear
    p.lineTo(176.0, 24.0);
    p.cubicTo(200.0, 31.0, 222.0, 58.0, 216.0, 112.0);
    // The bottom must stay entirely below the desk edge, otherwise the outline
    // curves back up into view and the cat looks like it is hovering.  The clip
    // does the cutting; this just has to get out of its way.
    p.cubicTo(212.0, 142.0, 50.0, 142.0, 46.0, 112.0);
    p.closeSubpath();
    return p;
}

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
    QColor body;
    QColor bodyEdge;
    QColor eye;

    QColor plate;
    QColor cap;
    QColor capWall;
    QColor capPressed;
    QColor capPressedWall;
    QColor capEdge;
    QColor legend;
    QColor legendPressed;
    QColor pad;
    QColor padStitch;
    QColor ink;      // outlines and the desk edge

    explicit Palette(const QColor &base)
        : body(base)
        , bodyEdge(shade(base, -122))
        , eye(QColor(0x2B, 0x2B, 0x2B))
        , plate(QColor(0xE8, 0xE9, 0xEE))
        , cap(QColor(0xFA, 0xFA, 0xFC))
        , capWall(QColor(0xC9, 0xCB, 0xD4))
        , capPressed(base)
        , capPressedWall(shade(base, -80))
        , capEdge(QColor(0x36, 0x36, 0x36))
        , legend(QColor(0x2B, 0x2B, 0x2B))
        , legendPressed(shade(base, -130))
        , pad(QColor(0xB9, 0xBB, 0xC3))
        , padStitch(QColor(0x93, 0x95, 0x9E))
        , ink(QColor(0x2B, 0x2B, 0x2B))
    {
    }
};

// Draws `face` with a faked extrusion of `depth` towards the viewer, which in
// the local spaces used here is +y.
void drawExtruded(QPainter &p, const QPainterPath &face, qreal depth,
                  const QColor &faceColor, const QColor &wallColor,
                  const QColor &edgeColor, qreal penW)
{
    if (depth > 0.01) {
        p.setPen(QPen(edgeColor, penW));
        p.setBrush(wallColor);
        p.drawPath(face.translated(0.0, depth));
    }
    p.setPen(QPen(edgeColor, penW));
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

const QHash<quint32, QPointF> &keyCentreMap()
{
    static const QHash<quint32, QPointF> map = [] {
        QHash<quint32, QPointF> m;
        for (const KeyCap &cap : keyCaps()) {
            if (cap.vk == 0)
                continue;
            m.insert(cap.vk, capRect(cap).center());
        }
        return m;
    }();
    return map;
}

} // namespace

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

namespace {

void drawKeyboard(QPainter &p, const PetFrame &f, const Palette &pal)
{
    QPainterPath plate;
    plate.addRoundedRect(QRectF(-1.7, -1.7, kBoardW + 3.4, kBoardH + 3.4), 3.0, 3.0);
    drawExtruded(p, plate, 3.0, pal.plate, pal.capWall, pal.ink, 1.2);

    QFont font;
    font.setBold(true);

    for (const KeyCap &cap : keyCaps()) {
        const QRectF r = capRect(cap);
        const bool down = (cap.vk != 0) && f.pressedKeys.contains(cap.vk);

        const QRectF face = down ? r.translated(0.0, kKeyDepth) : r;
        const qreal depth = down ? 0.0 : kKeyDepth;

        QPainterPath shape;
        shape.addRoundedRect(face, 1.2, 1.2);
        drawExtruded(p, shape, depth,
                     down ? pal.capPressed : pal.cap,
                     down ? pal.capPressedWall : pal.capWall,
                     pal.capEdge, 0.85);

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

        p.setPen(down ? pal.legendPressed : pal.legend);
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
    drawExtruded(p, face, 2.6, pal.pad, pal.padStitch, pal.ink, 1.1);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.padStitch, 0.9, Qt::DotLine));
    p.drawRoundedRect(QRectF(0.0, 0.0, kPadW, kPadH).adjusted(3.0, 3.0, -3.0, -3.0),
                      3.2, 3.2);
}

QPainterPath mouseBodyPath(const QPointF &c)
{
    const QRectF r(c.x() - kMouseW / 2.0, c.y() - kMouseH / 2.0, kMouseW, kMouseH);
    const qreal topR = r.width() * 0.5;
    const qreal botR = r.width() * 0.36;

    QPainterPath path;
    path.moveTo(r.left(), r.top() + topR);
    path.arcTo(QRectF(r.left(), r.top(), r.width(), topR * 2.0), 180.0, -180.0);
    path.lineTo(r.right(), r.bottom() - botR);
    path.arcTo(QRectF(r.right() - botR * 2.0, r.bottom() - botR * 2.0, botR * 2.0, botR * 2.0),
               0.0, -90.0);
    path.lineTo(r.left() + botR, r.bottom());
    path.arcTo(QRectF(r.left(), r.bottom() - botR * 2.0, botR * 2.0, botR * 2.0),
               270.0, -90.0);
    path.closeSubpath();
    return path;
}

void drawMouse(QPainter &p, const PetFrame &f, const Palette &pal, const QPointF &at)
{
    const QPainterPath body = mouseBodyPath(at);
    const QRectF box = body.boundingRect();

    drawExtruded(p, body, kMouseDepth, pal.cap, pal.capWall, pal.ink, 1.0);

    const qreal wheelHalfW = 2.1;
    const qreal buttonH = kMouseH * 0.44;
    const qreal cx = box.center().x();

    const QRectF leftCap(box.left(), box.top(), cx - wheelHalfW - box.left(), buttonH);
    const QRectF rightCap(cx + wheelHalfW, box.top(), box.right() - cx - wheelHalfW, buttonH);

    p.save();
    p.setClipPath(body);
    p.setPen(Qt::NoPen);
    p.setBrush(pal.cap);
    p.drawRect(leftCap);
    p.drawRect(rightCap);
    p.setBrush(pal.capPressed);
    if (f.mouseButtons[MBtnLeft])
        p.drawRect(leftCap);
    if (f.mouseButtons[MBtnRight])
        p.drawRect(rightCap);
    p.restore();

    p.setPen(QPen(pal.ink, 0.8));
    p.setBrush(Qt::NoBrush);
    p.drawRect(leftCap);
    p.drawRect(rightCap);

    const QRectF wheel(cx - wheelHalfW, box.top() + 2.6, wheelHalfW * 2.0, 7.6);
    p.setPen(QPen(pal.ink, 0.8));
    p.setBrush(f.mouseButtons[MBtnMiddle] ? pal.capPressed : pal.capWall);
    p.drawRoundedRect(wheel, 1.6, 1.6);

    p.setPen(QPen(pal.ink, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawPath(body);
}

// ---------------------------------------------------------------------------
// Cat
// ---------------------------------------------------------------------------

void drawCatBody(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const QPainterPath body = catBodyPath();

    p.setPen(QPen(pal.bodyEdge, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(body);

    const qreal eyeY = kCatCy - 6.0;
    const qreal eyeLx = kCatCx - 15.0;
    const qreal eyeRx = kCatCx + 15.0;

    const bool happy = (f.mood == Mood::Happy);
    const bool wide = (f.mood == Mood::Surprised || f.mood == Mood::Drag);

    p.setPen(Qt::NoPen);
    p.setBrush(pal.eye);

    if (happy) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.eye, 2.4, Qt::SolidLine, Qt::RoundCap));
        for (qreal ex : {eyeLx, eyeRx}) {
            QPainterPath arc;
            arc.moveTo(ex - 5.0, eyeY + 2.0);
            arc.quadTo(ex, eyeY - 5.0, ex + 5.0, eyeY + 2.0);
            p.drawPath(arc);
        }
    } else {
        const qreal r = kEyeR * (wide ? 1.35 : 1.0) * (1.0 - f.blink * 0.85);
        for (qreal ex : {eyeLx, eyeRx})
            p.drawEllipse(QPointF(ex, eyeY), r, qMax(0.6, r));

        p.setBrush(QColor(0xFF, 0xFF, 0xFF, 235));
        const qreal hr = qMax(0.5, r * 0.34);
        p.drawEllipse(QPointF(eyeLx - r * 0.22 + f.gaze.x() * r * 0.35,
                              eyeY - r * 0.30 + f.gaze.y() * r * 0.35), hr, hr);
        p.drawEllipse(QPointF(eyeRx - r * 0.22 + f.gaze.x() * r * 0.35,
                              eyeY - r * 0.30 + f.gaze.y() * r * 0.35), hr, hr);
    }

    // The mouth sits just left of the midpoint between the eyes; that offset is
    // the whole trick to making the face look turned rather than symmetrical.
    const qreal mx = kCatCx - 4.0;
    const qreal my = kCatCy + 10.0;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.eye, 2.0, Qt::SolidLine, Qt::RoundCap));

    if (happy) {
        QPainterPath smile;
        smile.moveTo(mx - 4.5, my - 1.0);
        smile.quadTo(mx, my + 5.0, mx + 4.5, my - 1.0);
        p.drawPath(smile);
    } else if (f.mood == Mood::Surprised) {
        p.drawEllipse(QPointF(mx, my), 2.0, 2.6);
    } else {
        QPainterPath w;
        w.moveTo(mx - 4.2, my - 0.5);
        w.cubicTo(mx - 2.8, my + 3.2, mx - 1.1, my + 3.2, mx, my + 0.8);
        w.cubicTo(mx + 1.1, my + 3.2, mx + 2.8, my + 3.2, mx + 4.2, my - 0.5);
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

// A limb that tapers from the shoulder down to the paw.  Uniform-width tubes
// with round caps read as tentacles at this scale; the taper is what makes it
// look like a limb.
void drawLimb(QPainter &p, const QPointF &from, const QPointF &to,
              qreal wFrom, qreal wTo, const Palette &pal)
{
    const QPointF d = to - from;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 1.0)
        return;

    // One gentle bow outwards, so the limb is not a straight stick.
    const QPointF n(-d.y() / len, d.x() / len);
    QPainterPath centre;
    centre.moveTo(from);
    centre.quadTo(from + d * 0.5 + n * (len * 0.16), to);

    // Walk the centreline, offsetting by a linearly interpolated half-width.
    QVector<QPointF> edge;
    constexpr int kSteps = 14;
    for (int i = 0; i <= kSteps; ++i) {
        const qreal t = qreal(i) / kSteps;
        const QPointF c = centre.pointAtPercent(t);
        const qreal half = (wFrom + (wTo - wFrom) * t) * 0.5;

        const QPointF a = centre.pointAtPercent(qMax(0.0, t - 0.02));
        const QPointF b = centre.pointAtPercent(qMin(1.0, t + 0.02));
        const QPointF dd = b - a;
        const qreal dl = std::hypot(dd.x(), dd.y());
        const QPointF nn = dl > 0.001 ? QPointF(-dd.y() / dl, dd.x() / dl) : n;
        edge.append(c + nn * half);
    }
    for (int i = kSteps; i >= 0; --i) {
        const qreal t = qreal(i) / kSteps;
        const QPointF c = centre.pointAtPercent(t);
        const qreal half = (wFrom + (wTo - wFrom) * t) * 0.5;

        const QPointF a = centre.pointAtPercent(qMax(0.0, t - 0.02));
        const QPointF b = centre.pointAtPercent(qMin(1.0, t + 0.02));
        const QPointF dd = b - a;
        const qreal dl = std::hypot(dd.x(), dd.y());
        const QPointF nn = dl > 0.001 ? QPointF(-dd.y() / dl, dd.x() / dl) : n;
        edge.append(c - nn * half);
    }

    QPainterPath path;
    path.moveTo(edge.first());
    for (int i = 1; i < edge.size(); ++i)
        path.lineTo(edge.at(i));
    path.closeSubpath();

    p.setPen(QPen(pal.bodyEdge, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(path);
}

// A paw: a rounded pad with three toes along the leading edge.
QPainterPath pawPath(const QPointF &c, qreal w, qreal h)
{
    const qreal hw = w * 0.5;
    const qreal hh = h * 0.5;

    QPainterPath p;
    p.moveTo(c.x() - hw, c.y() - hh * 0.10);
    // One smooth dome over the back of the paw.
    p.cubicTo(c.x() - hw * 0.92, c.y() - hh * 1.30,
              c.x() + hw * 0.92, c.y() - hh * 1.30,
              c.x() + hw, c.y() - hh * 0.10);
    p.lineTo(c.x() + hw, c.y() + hh * 0.30);

    // Three toes along the bottom, walked right to left.
    const qreal tw = w / 3.0;
    for (int i = 2; i >= 0; --i) {
        const qreal x1 = c.x() - hw + tw * (i + 1);
        const qreal x0 = c.x() - hw + tw * i;
        p.cubicTo(QPointF(x1 - tw * 0.22, c.y() + hh * 1.00),
                  QPointF(x0 + tw * 0.22, c.y() + hh * 1.00),
                  QPointF(x0, c.y() + hh * 0.30));
    }
    p.closeSubpath();
    return p;
}

void drawPaw(QPainter &p, const QPointF &c, qreal press, const Palette &pal,
             qreal scale = 1.0)
{
    // Pressing squashes the paw and drops it a touch, which is what sells the
    // "hit the key" motion at this size.
    const QPointF at(c.x(), c.y() + press * 1.6 * scale);
    const qreal w = 11.5 * scale * (1.0 + press * 0.06);
    const qreal h = 12.5 * scale * (1.0 - press * 0.22);

    p.setPen(QPen(pal.bodyEdge, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(pawPath(at, w, h));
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
    p.setPen(QPen(QColor(0x8A, 0x6A, 0x4A, alpha), 1.1));
    p.setBrush(QColor(0xFF, 0xFF, 0xFF, alpha));
    p.drawPath(box.united(tail));

    p.setPen(QColor(0x4A, 0x36, 0x28, alpha));
    p.setFont(font);
    p.drawText(QRectF(x, y, w, h), Qt::AlignCenter, text);
}

} // namespace

// ---------------------------------------------------------------------------
// Public surface
// ---------------------------------------------------------------------------

QSize PetRenderer::canvasUnits()
{
    return QSize(int(kCanvasW), int(kCanvasH));
}

bool PetRenderer::hasKey(quint32 vk)
{
    return keyCentreMap().contains(vk);
}

QPointF PetRenderer::keyCentre(quint32 vk)
{
    return keyCentreMap().value(vk, leftPawRestPosition());
}

QPointF PetRenderer::leftPawRestPosition()
{
    // Resting on the home row under the F key, which is where a left hand
    // would sit.
    return keyCentreMap().value(0x46, QPointF(45.5, 2.5 * kKeyPitch));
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
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(pal.ink, 3.0, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(kEdgeLx, kEdgeLy), QPointF(kEdgeRx, kEdgeRy));

    // --- 2. hardware on the desk ------------------------------------------
    painter.save();
    painter.setWorldTransform(padTransform(), true);
    drawMousePad(painter, pal);
    drawMouse(painter, frame, pal, frame.mousePos);
    painter.restore();

    painter.save();
    painter.setWorldTransform(boardTransform(), true);
    drawKeyboard(painter, frame, pal);
    painter.restore();

    // --- 3. where the paws land, in canvas space ---------------------------
    const QPointF keyPawAt = boardTransform().map(frame.leftPaw);
    const QPointF mousePawAt = padTransform().map(frame.mousePos);

    // --- 4. limbs, then the cat over their shoulders -----------------------
    drawLimb(painter, kShoulderKey, keyPawAt + QPointF(0.0, -3.0), 26.0, 9.0, pal);
    drawLimb(painter, kShoulderMouse, mousePawAt + QPointF(0.0, -3.0), 26.0, 9.0, pal);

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
    drawPaw(painter, keyPawAt, frame.leftPawPress, pal);
    drawPaw(painter, mousePawAt, frame.rightPawPress, pal, 1.15);

    if (frame.bubbleOpacity > 0.01 && !frame.bubble.isEmpty())
        drawBubble(painter, frame);

    painter.restore();
}

QIcon PetRenderer::makeIcon(int size)
{
    if (size < 8)
        size = 8;

    const int factor = 4;
    const int big = size * factor;

    QPixmap canvas(big, big);
    canvas.fill(Qt::transparent);
    {
        QPainter p(&canvas);
        PetFrame frame;
        frame.time = 0.0;
        frame.leftPaw = leftPawRestPosition();
        frame.mousePos = mouseRestPosition();
        render(p, canvas.size(), frame);
    }

    const qreal scale = big / kCanvasW;
    const qreal offsetY = (big - kCanvasH * scale) / 2.0;
    const QRectF headRect(72.0 * scale, offsetY + 0.0 * scale,
                          128.0 * scale, 128.0 * scale);

    const QPixmap cropped = canvas.copy(headRect.toRect());
    return QIcon(cropped.scaled(size, size, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation));
}

} // namespace pet
