#include "PetRenderer.h"

#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QRadialGradient>
#include <QRectF>
#include <QTransform>

#include <cmath>

namespace pet {

namespace {

// ---------------------------------------------------------------------------
// Canvas geometry
// ---------------------------------------------------------------------------

constexpr qreal kCanvasW = 230.0;
constexpr qreal kCanvasH = 170.0;

// The desk surface is its own coordinate space, measured in "desk units".  The
// keyboard, the mouse pad, the mouse and the paws are all drawn flat in this
// space and then projected onto a trapezoid, which is what produces the angled
// view.  One desk unit is roughly one canvas unit at the front edge.
constexpr qreal kDeskW = 210.0;
constexpr qreal kDeskH = 48.0;

// Where the desk sits on the canvas.  The camera is up and to the cat's left,
// so the desk is a trapezoid that converges to the *right*: the near (left)
// edge is tall, the far (right) edge is shorter and rides higher up the frame.
// The convergence is not cosmetic -- a projective map onto a trapezoid also
// compresses the rows towards the far edge, and that compression is what reads
// as "seen from an angle" rather than "squashed".
constexpr qreal kDeskNearLx = 6.0;   // nearest corner: desk front-left
constexpr qreal kDeskNearLy = 104.0;
constexpr qreal kDeskNearRx = 226.0; // desk front-right
constexpr qreal kDeskNearRy = 78.0;
constexpr qreal kDeskFarRx  = 208.0; // farthest corner: desk back-right
constexpr qreal kDeskFarRy  = 34.0;
constexpr qreal kDeskFarLx  = 28.0;  // desk back-left
constexpr qreal kDeskFarLy  = 44.0;

// Keyboard, in desk units.
constexpr qreal kPitch    = 8.1;
constexpr qreal kKeyGap   = 0.95;
constexpr qreal kKbX      = 2.0;
constexpr qreal kKbY      = 3.5;
constexpr qreal kKeyDepth = 1.15; // fake extrusion towards the viewer

// Mouse pad and mouse, in desk units.
constexpr qreal kPadX = 157.0;
constexpr qreal kPadY = 1.5;
constexpr qreal kPadW = 50.0;
constexpr qreal kPadH = 45.0;
constexpr qreal kMouseW = 22.0;
constexpr qreal kMouseH = 26.0;
constexpr qreal kMouseDepth = 4.0;

// Gap between the mouse and the pad's edge.
constexpr qreal kPadMargin = 2.0;

// The cat is drawn in canvas space and sits *in front of* the desk -- nearest
// the camera -- so it is painted after the surface and occludes it, rather than
// being cut off by it.  It is not part of the projected plane; putting a Q-version
// face through a perspective transform just makes the features unreadable.
constexpr qreal kHeadX = 86.0;
constexpr qreal kHeadY = 124.0;
constexpr qreal kHeadRx = 26.0;
constexpr qreal kHeadRy = 24.0;

// How far down the head the facial features sit.  The camera looks down at the
// cat, so the muzzle and eyes drop towards the chin and more of the forehead is
// visible -- that shift is the whole "seen from above" cue.
constexpr qreal kFaceDrop = 6.5;

QPointF keyboardOrigin() { return QPointF(kKbX, kKbY); }

QTransform deskTransform()
{
    // Built once.  The source is the desk's own rectangle; the destination is
    // the trapezoid on the canvas.  quadToQuad solves for the full projective
    // map, so the interior is interpolated correctly and not merely sheared.
    static const QTransform transform = [] {
        const QPolygonF src{QPointF(0.0, 0.0), QPointF(kDeskW, 0.0),
                            QPointF(kDeskW, kDeskH), QPointF(0.0, kDeskH)};
        const QPolygonF dst{QPointF(kDeskFarLx, kDeskFarLy),
                            QPointF(kDeskFarRx, kDeskFarRy),
                            QPointF(kDeskNearRx, kDeskNearRy),
                            QPointF(kDeskNearLx, kDeskNearLy)};
        QTransform t;
        QTransform::quadToQuad(src, dst, t);
        return t;
    }();
    return transform;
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
    QColor bodyDark;
    QColor outline;
    QColor earInner;
    QColor eye;
    QColor blush;
    QColor muzzle;

    // Desk hardware.  Deliberately desaturated so the orange cat stays the
    // focal point.
    QColor plate;
    QColor plateEdge;
    QColor cap;
    QColor capWall;
    QColor capPressed;
    QColor capPressedWall;
    QColor capEdge;
    QColor legend;
    QColor legendPressed;
    QColor pad;
    QColor padStitch;
    QColor desk;
    QColor deskEdge;

    explicit Palette(const QColor &base)
        : body(base)
        , bodyDark(shade(base, -22))
        , outline(shade(base, -104))
        , earInner(QColor(0xF7, 0x9E, 0xA8))
        , eye(QColor(0x3B, 0x2A, 0x20))
        , blush(QColor(0xFF, 0x8F, 0xA3))
        , muzzle(QColor(0xFF, 0xEE, 0xD8))
        , plate(QColor(0x27, 0x28, 0x30))
        , plateEdge(QColor(0x14, 0x15, 0x1A))
        , cap(QColor(0x4E, 0x50, 0x5D))
        , capWall(QColor(0x30, 0x31, 0x3B))
        , capPressed(base)
        , capPressedWall(shade(base, -70))
        , capEdge(QColor(0x1C, 0x1D, 0x24))
        , legend(QColor(0xCF, 0xD2, 0xDE))
        , legendPressed(shade(base, -115))
        , pad(QColor(0x2C, 0x2E, 0x39))
        , padStitch(QColor(0x44, 0x47, 0x55))
        , desk(QColor(0x1A, 0x1B, 0x22))
        , deskEdge(QColor(0x0E, 0x0F, 0x13))
    {
    }
};

QPainterPath triangle(const QPointF &a, const QPointF &b, const QPointF &c)
{
    QPainterPath path;
    path.moveTo(a);
    path.lineTo(b);
    path.lineTo(c);
    path.closeSubpath();
    return path;
}

QPointF toward(const QPointF &p, const QPointF &target, qreal t)
{
    return p + (target - p) * t;
}

// Draws `face` with a faked extrusion of `depth` towards the viewer, which in
// desk space is +y.  This is what gives keycaps and the mouse a visible front
// wall instead of looking like stickers printed on a tilted card.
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
// Keyboard geometry lookups (all in desk units)
// ---------------------------------------------------------------------------

QRectF capRect(const KeyCap &cap)
{
    const QPointF o = keyboardOrigin();
    return QRectF(o.x() + cap.x * kPitch,
                  o.y() + cap.row * kPitch,
                  cap.w * kPitch - kKeyGap,
                  kPitch - kKeyGap);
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

// ---------------------------------------------------------------------------
// Desk surface
// ---------------------------------------------------------------------------

void drawDeskSurface(QPainter &p, const Palette &pal)
{
    // Without this the keyboard and the pad look like two stickers floating in
    // mid-air; the slab is what turns the projection into a place.
    QPainterPath face;
    face.addRoundedRect(QRectF(0.0, 0.0, kDeskW, kDeskH), 5.0, 5.0);
    drawExtruded(p, face, 3.4, pal.desk, pal.deskEdge, pal.deskEdge, 1.0);
}

// ---------------------------------------------------------------------------
// Mouse pad
// ---------------------------------------------------------------------------

void drawMousePad(QPainter &p, const Palette &pal)
{
    const QRectF pad(kPadX, kPadY, kPadW, kPadH);

    QPainterPath face;
    face.addRoundedRect(pad, 4.5, 4.5);
    drawExtruded(p, face, 2.4, pal.pad, pal.plateEdge, pal.plateEdge, 0.9);

    // Stitching, inset from the edge.
    p.setBrush(Qt::NoBrush);
    QColor stitch = pal.padStitch;
    stitch.setAlpha(150);
    p.setPen(QPen(stitch, 0.7, Qt::DotLine));
    p.drawRoundedRect(pad.adjusted(2.8, 2.8, -2.8, -2.8), 2.8, 2.8);
}

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

void drawKeyboard(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const QPointF o = keyboardOrigin();
    const qreal boardW = kBoardUnits * kPitch - kKeyGap;

    // Chassis.
    QPainterPath plate;
    plate.addRoundedRect(QRectF(o.x() - 1.7, o.y() - 1.7,
                                boardW + 3.4, kRowCount * kPitch - kKeyGap + 3.4),
                         2.8, 2.8);
    drawExtruded(p, plate, 2.6, pal.plate, pal.plateEdge, pal.plateEdge, 1.0);

    QFont font;
    font.setBold(true);

    for (const KeyCap &cap : keyCaps()) {
        const QRectF r = capRect(cap);
        const bool down = (cap.vk != 0) && f.pressedKeys.contains(cap.vk);

        // A depressed cap sinks: its face drops by the full depth and its front
        // wall vanishes, so the cap ends up flush with the chassis.
        const QRectF face = down ? r.translated(0.0, kKeyDepth) : r;
        const qreal depth = down ? 0.0 : kKeyDepth;

        QPainterPath shape;
        shape.addRoundedRect(face, 1.1, 1.1);
        drawExtruded(p, shape, depth,
                     down ? pal.capPressed : pal.cap,
                     down ? pal.capPressedWall : pal.capWall,
                     pal.capEdge, 0.8);

        const QString legend = keyLegend(cap);
        if (legend.isEmpty())
            continue;

        // Legends are sized in desk units; the painter's combined transform
        // turns them into device pixels, and Qt rasterises them through the
        // projection so they lean with the board instead of floating over it.
        qreal size = (legend.size() == 1) ? 4.3 : 3.1;
        if (cap.w >= 1.4)
            size = 2.9;
        if (cap.w >= 2.0)
            size = 2.5;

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
// Mouse
// ---------------------------------------------------------------------------

QPainterPath mouseBodyPath(const QPointF &c)
{
    const QRectF r(c.x() - kMouseW / 2.0, c.y() - kMouseH / 2.0, kMouseW, kMouseH);
    const qreal topR = r.width() * 0.5; // fully domed at the top
    const qreal botR = r.width() * 0.36;

    // Built from explicit arcs rather than hand-placed cubics: getting the
    // control points wrong by a few units turns the silhouette into a circle,
    // which is exactly what a mouse must not look like.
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

    drawExtruded(p, body, kMouseDepth, pal.plate, pal.plateEdge, pal.plateEdge, 0.9);

    // Buttons are drawn as two separate caps with the scroll wheel in the gap
    // between them.  A single split line reads as a keyhole the moment the paw
    // covers part of it; two distinct caps read as a mouse at any size.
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

    // Outline the caps so they stay legible against the body.
    p.setPen(QPen(pal.capEdge, 0.7));
    p.setBrush(Qt::NoBrush);
    p.drawRect(leftCap);
    p.drawRect(rightCap);

    // Scroll wheel, sitting in the gap between the two caps.
    const QRectF wheel(cx - wheelHalfW, box.top() + 2.6, wheelHalfW * 2.0, 7.6);
    p.setPen(QPen(pal.capEdge, 0.7));
    p.setBrush(f.mouseButtons[MBtnMiddle] ? pal.capPressed : pal.cap);
    p.drawRoundedRect(wheel, 1.6, 1.6);

    // Body outline last, so nothing paints over it.
    p.setPen(QPen(pal.plateEdge, 0.9));
    p.setBrush(Qt::NoBrush);
    p.drawPath(body);
}

// ---------------------------------------------------------------------------
// The cat (canvas space: it stands behind the desk, facing the viewer)
// ---------------------------------------------------------------------------

void drawTail(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const qreal sway = std::sin(f.time * 1.6) * 3.5;

    QPainterPath tail;
    tail.moveTo(48.0, 164.0);
    tail.cubicTo(22.0 + sway, 168.0, 2.0 + sway, 142.0, 12.0 + sway, 120.0);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.outline, 8.5, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
    p.setPen(QPen(pal.body, 5.0, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
}

void drawEar(QPainter &p, const Palette &pal, const QPointF &a, const QPointF &b,
             const QPointF &c)
{
    const QPointF centroid((a.x() + b.x() + c.x()) / 3.0,
                           (a.y() + b.y() + c.y()) / 3.0);

    p.setPen(QPen(pal.outline, 2.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(triangle(a, b, c));

    p.setPen(Qt::NoPen);
    p.setBrush(pal.earInner);
    p.drawPath(triangle(toward(a, centroid, 0.34),
                        toward(b, centroid, 0.28),
                        toward(c, centroid, 0.34)));
}

void drawOpenEye(QPainter &p, const QPointF &c, qreal rx, qreal ry,
                 const QPointF &gaze, const Palette &pal)
{
    p.setPen(Qt::NoPen);
    p.setBrush(pal.eye);
    p.drawEllipse(c, rx, ry);

    const QPointF h(c.x() - rx * 0.30 + gaze.x() * rx * 0.34,
                    c.y() - ry * 0.34 + gaze.y() * ry * 0.34);
    p.setBrush(QColor(0xFF, 0xFF, 0xFF, 235));
    p.drawEllipse(h, rx * 0.30, ry * 0.26);

    p.setBrush(QColor(0xFF, 0xFF, 0xFF, 140));
    p.drawEllipse(QPointF(c.x() + rx * 0.30, c.y() + ry * 0.36), rx * 0.16, ry * 0.14);
}

void drawHappyEye(QPainter &p, const QPointF &c, qreal scale, const Palette &pal)
{
    QPainterPath path;
    path.moveTo(c.x() - 6.5 * scale, c.y() + 2.5 * scale);
    path.quadTo(c.x(), c.y() - 7.5 * scale, c.x() + 6.5 * scale, c.y() + 2.5 * scale);
    p.setPen(QPen(pal.eye, 2.5 * scale, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

void drawMouth(QPainter &p, const PetFrame &f, const Palette &pal, const QPointF &head,
               qreal dx)
{
    const qreal cx = head.x() + dx;
    const qreal my = head.y() + 16.0 + kFaceDrop;

    switch (f.mood) {
    case Mood::Happy: {
        QPainterPath smile;
        smile.moveTo(cx - 5.8, my - 1.0);
        smile.quadTo(cx, my + 8.0, cx + 5.8, my - 1.0);
        smile.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x7A, 0x33, 0x3A));
        p.drawPath(smile);

        QPainterPath tongue;
        tongue.moveTo(cx - 3.4, my + 3.5);
        tongue.quadTo(cx, my + 8.0, cx + 3.4, my + 3.5);
        tongue.quadTo(cx, my + 2.0, cx - 3.4, my + 3.5);
        p.setBrush(QColor(0xFF, 0x8F, 0xA3));
        p.drawPath(tongue);
        break;
    }
    case Mood::Surprised:
        p.setPen(QPen(pal.eye, 1.7));
        p.setBrush(QColor(0x7A, 0x33, 0x3A));
        p.drawEllipse(QPointF(cx, my + 2.0), 2.7, 3.4);
        break;

    default: {
        // The classic cat "omega".
        QPainterPath w;
        w.moveTo(cx - 5.2, my);
        w.cubicTo(cx - 3.5, my + 4.6, cx - 1.4, my + 4.6, cx, my + 1.2);
        w.cubicTo(cx + 1.4, my + 4.6, cx + 3.5, my + 4.6, cx + 5.2, my);
        p.setPen(QPen(pal.eye, 1.9, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(w);
        break;
    }
    }
}

// How far the head is turned, 0 = dead-on, 1 = full profile.  The cat faces
// slightly towards the mouse, which is the side the action happens on.
constexpr qreal kHeadTurn = 0.50;

void drawCat(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const qreal bob = f.breath * 0.9;
    const QPointF head(kHeadX, kHeadY + bob);

    // A three-quarter turn rather than a dead-on stare.  Everything on the face
    // slides towards the side the cat is looking; the eye on the far side
    // shrinks and converges towards the centre, and the far ear pulls in.  That
    // combination is what makes a flat ellipse read as a turned head.
    constexpr qreal turn = kHeadTurn;
    const qreal slide = turn * 6.5;
    const qreal farScale = 1.0 - turn * 0.30;
    const qreal nearScale = 1.0 + turn * 0.06;

    // Body first: a shoulder blob, cropped by the bottom of the frame because
    // the cat is the closest thing to the camera.
    QPainterPath bodyPath;
    bodyPath.addEllipse(QPointF(kHeadX, 160.0 + bob), 36.0, 32.0);
    p.setPen(QPen(pal.outline, 2.5));
    p.setBrush(pal.bodyDark);
    p.drawPath(bodyPath);

    // Ears.  The far one is pulled in towards the crown.
    const qreal droop = (f.mood == Mood::Happy) ? -2.5 : 0.0;
    const qreal tilt = std::sin(f.time * 1.3) * 1.2;
    // Ears are short: looking down at a cat foreshortens them and spreads them
    // towards the sides of the head.
    drawEar(p, pal, QPointF(kHeadX - 29.0 + turn * 2.5, head.y() - 7.0),
            QPointF(kHeadX - 18.0 + tilt + turn * 4.0, head.y() - 33.0 + droop),
            QPointF(kHeadX - 1.0 + turn * 2.5, head.y() - 15.0));
    drawEar(p, pal, QPointF(kHeadX + 29.0 + turn * 3.0, head.y() - 7.0),
            QPointF(kHeadX + 18.0 + tilt + turn * 5.0, head.y() - 35.0 + droop),
            QPointF(kHeadX + 1.0 + turn * 3.0, head.y() - 15.0));

    // Head.  The highlight slides with the turn so the sphere reads as lit from
    // the side the cat is facing.
    QRadialGradient grad(QPointF(head.x() - 8.0 + slide, head.y() - 14.0), 52.0);
    grad.setColorAt(0.00, shade(pal.body, 32));
    grad.setColorAt(0.62, pal.body);
    grad.setColorAt(1.00, pal.bodyDark);

    p.setPen(QPen(pal.outline, 2.5));
    p.setBrush(grad);
    p.drawEllipse(head, kHeadRx, kHeadRy);

    // Muzzle, sliding towards the near side.
    p.setPen(Qt::NoPen);
    p.setBrush(pal.muzzle);
    p.drawEllipse(QPointF(head.x() + slide * 0.80, head.y() + 9.5 + kFaceDrop), 16.5, 12.0);

    // Blush: the far cheek is barely visible once the head turns.
    QColor blush = pal.blush;
    blush.setAlpha(f.mood == Mood::Happy ? 130 : 78);
    p.setBrush(blush);
    p.drawEllipse(QPointF(head.x() - 23.0 + slide * 1.25, head.y() + 8.5 + kFaceDrop),
                  6.8 * farScale, 4.4);
    p.drawEllipse(QPointF(head.x() + 23.0 + slide * 1.05, head.y() + 8.5 + kFaceDrop),
                  6.8, 4.4);

    // Eyes: the far one slides further (converging) and shrinks.
    const qreal eyeY = head.y() - 3.0 + kFaceDrop;
    const qreal eyeLx = head.x() - 12.5 + slide * 1.55;
    const qreal eyeRx = head.x() + 12.5 + slide * 0.55;

    if (f.mood == Mood::Happy) {
        drawHappyEye(p, QPointF(eyeLx, eyeY), farScale, pal);
        drawHappyEye(p, QPointF(eyeRx, eyeY), nearScale, pal);
    } else {
        qreal rx = 6.4;
        qreal ry = 7.6;
        if (f.mood == Mood::Surprised || f.mood == Mood::Drag) {
            rx *= 1.22;
            ry *= 1.22;
        }
        ry = qMax(0.8, ry * (1.0 - f.blink));
        drawOpenEye(p, QPointF(eyeLx, eyeY), rx * farScale, ry * farScale, f.gaze, pal);
        drawOpenEye(p, QPointF(eyeRx, eyeY), rx * nearScale, ry * nearScale, f.gaze, pal);
    }

    // Nose, following the muzzle.
    const qreal nx = head.x() + slide * 0.92;
    QPainterPath nose;
    nose.moveTo(nx - 3.1, head.y() + 5.5 + kFaceDrop);
    nose.lineTo(nx + 3.1, head.y() + 5.5 + kFaceDrop);
    nose.quadTo(nx, head.y() + 9.5 + kFaceDrop, nx - 3.1, head.y() + 5.5 + kFaceDrop);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xE0, 0x6C, 0x7A));
    p.drawPath(nose);

    drawMouth(p, f, pal, head, slide * 0.92);

    // Whiskers, anchored to the shifted muzzle and shorter on the far side.
    QColor whisker = pal.outline;
    whisker.setAlpha(140);
    p.setPen(QPen(whisker, 1.3, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 2; ++i) {
        const qreal y0 = head.y() + 6.0 + kFaceDrop + i * 5.0;
        const qreal y1 = y0 + (i == 0 ? -3.0 : 3.0);
        const qreal farX = head.x() - 25.0 + slide * 1.1;
        const qreal nearX = head.x() + 25.0 + slide * 0.9;
        p.drawLine(QPointF(farX, y0), QPointF(farX - 15.0 * farScale, y1));
        p.drawLine(QPointF(nearX, y0), QPointF(nearX + 15.0 * (1.0 + turn * 0.10), y1));
    }
}

// ---------------------------------------------------------------------------
// Paws (drawn in desk space, so they sit on the projected surface)
// ---------------------------------------------------------------------------

// The paws have no visible forearm.  That is how these overlays are always
// drawn: an anatomically correct arm crossing the keycaps just muddies a board
// that has to stay legible at a glance.
//
// `scale` exists because one paw size cannot suit both: a paw has to be small
// enough to leave a keycap readable, and large enough to look like it is
// actually holding a mouse.
void drawPaw(QPainter &p, const QPointF &c, qreal press, const Palette &pal,
             qreal scale = 1.0)
{
    // Pressing squashes the paw and drops it a touch, which is what sells the
    // "hit the key" motion at this size.
    const QPointF at(c.x(), c.y() + press * 1.3 * scale);
    const qreal rx = (4.9 + press * 0.5) * scale;
    const qreal ry = (5.0 - press * 1.1) * scale; // taller: the plane is tilted

    p.setPen(QPen(pal.outline, 1.7));
    p.setBrush(pal.body);
    p.drawEllipse(at, rx, ry);

    // Two toe creases.
    QColor crease = pal.outline;
    crease.setAlpha(110);
    p.setPen(QPen(crease, 0.85, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(at.x() - 1.5 * scale, at.y() - ry + 0.8 * scale),
               QPointF(at.x() - 1.5 * scale, at.y() + 0.2 * scale));
    p.drawLine(QPointF(at.x() + 1.5 * scale, at.y() - ry + 0.8 * scale),
               QPointF(at.x() + 1.5 * scale, at.y() + 0.2 * scale));

    p.setPen(QPen(pal.outline, 1.7));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(at, rx, ry);
}

// ---------------------------------------------------------------------------
// Speech bubble (canvas space)
// ---------------------------------------------------------------------------

void drawBubble(QPainter &p, const PetFrame &f)
{
    QFont font;
    font.setPixelSize(9); // canvas units, same space as the geometry

    const QFontMetricsF fm(font);
    const QString text = fm.elidedText(f.bubble, Qt::ElideRight, 70.0);
    const qreal textW = qMin(fm.horizontalAdvance(text), 70.0);
    const qreal w = qBound(24.0, textW + 10.0, 78.0);
    const qreal h = 16.0;

    // Top-right corner: the only genuinely empty part of the scene, and still
    // adjacent to the cat's head so the tail can point at it.
    const qreal x = kCanvasW - w - 6.0;
    const qreal y = 8.0;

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
    return keyCentreMap().value(0x46, QPointF(41.4, kKbY + 2.5 * kPitch));
}

QRectF PetRenderer::mouseTravelRect()
{
    // The rectangle the mouse's *centre* may occupy: the pad, shrunk by half a
    // mouse plus a margin.  The window maps the real cursor's normalised
    // position onto this, which is what makes the mouse track the pointer.
    const qreal halfW = kMouseW / 2.0 + kPadMargin;
    const qreal halfH = kMouseH / 2.0 + kPadMargin;
    return QRectF(kPadX + halfW, kPadY + halfH,
                  kPadW - halfW * 2.0, kPadH - halfH * 2.0);
}

QPointF PetRenderer::mouseRestPosition()
{
    const QRectF travel = mouseTravelRect();
    return travel.center();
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

    // Contact shadow under the desk, so it reads as sitting on the desktop
    // rather than floating in it.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 34));
    painter.drawRoundedRect(QRectF(6.0, 40.0, kCanvasW - 18.0, 62.0), 12.0, 12.0);

    // Back to front.  The desk surface is the furthest thing; the cat sits in
    // front of it and is therefore painted *over* it, which is what makes the
    // cat read as being nearer than the keyboard rather than behind it.
    painter.save();
    painter.setWorldTransform(deskTransform(), true);
    drawDeskSurface(painter, pal);
    drawMousePad(painter, pal);
    drawKeyboard(painter, frame, pal);
    drawMouse(painter, frame, pal, frame.mousePos);
    painter.restore();

    drawTail(painter, frame, pal);
    drawCat(painter, frame, pal);

    // The paws go back onto the projected surface, but on top of the cat: they
    // rest on keys and on the mouse, both of which are behind the cat.
    painter.save();
    painter.setWorldTransform(deskTransform(), true);
    drawPaw(painter, frame.leftPaw, frame.leftPawPress, pal);
    drawPaw(painter, frame.mousePos + QPointF(0.0, 2.5), frame.rightPawPress, pal, 1.45);
    painter.restore();

    if (frame.bubbleOpacity > 0.01 && !frame.bubble.isEmpty())
        drawBubble(painter, frame);

    painter.restore();
}

QIcon PetRenderer::makeIcon(int size)
{
    if (size < 8)
        size = 8;

    // Render large, then crop to the head: at 16 px the whole desk scene is an
    // unreadable smear, but a face still reads.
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

    // render() letterboxes the canvas into a square, so the head's canvas
    // coordinates have to be mapped through the same transform.
    const qreal scale = big / kCanvasW;
    const qreal offsetY = (big - kCanvasH * scale) / 2.0;
    const QRectF headRect(52.0 * scale, offsetY + 86.0 * scale,
                          68.0 * scale, 68.0 * scale);

    const QPixmap cropped = canvas.copy(headRect.toRect());
    return QIcon(cropped.scaled(size, size, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation));
}

} // namespace pet
