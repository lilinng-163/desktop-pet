#include "PetRenderer.h"

#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>
#include <QRectF>

#include <cmath>

namespace pet {

namespace {

constexpr qreal kPi = 3.14159265358979323846;

// ---------------------------------------------------------------------------
// Canvas geometry
// ---------------------------------------------------------------------------

constexpr qreal kCanvasW = 180.0;
constexpr qreal kCanvasH = 118.0;

// Keyboard: 7.2 units of pitch, 0.85 of which is the gap between caps.
constexpr qreal kPitch    = 7.2;
constexpr qreal kKeyGap   = 0.85;
constexpr qreal kKbX      = 4.0;
constexpr qreal kKbY      = 70.0;

// Mouse, just off the right edge of the board so the cat's arm only has a
// short distance left to reach.
constexpr qreal kMouseW = 28.0;
constexpr qreal kMouseH = 32.0;

// The cat, sitting behind the desk.  Only its head, shoulders and paws are
// above the keyboard line.
constexpr qreal kHeadX = 66.0;
constexpr qreal kHeadY = 34.0;
constexpr qreal kHeadRx = 24.0;
constexpr qreal kHeadRy = 22.0;

QPointF keyboardOrigin() { return QPointF(kKbX, kKbY); }

QPointF mouseCentreInternal()
{
    return QPointF(kKbX + kBoardUnits * kPitch - kKeyGap + 19.0,
                   kKbY + 2.5 * kPitch + 4.0);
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
    QColor capPressed;
    QColor capEdge;
    QColor legend;
    QColor legendPressed;

    explicit Palette(const QColor &base)
        : body(base)
        , bodyDark(shade(base, -22))
        , outline(shade(base, -104))
        , earInner(QColor(0xF7, 0x9E, 0xA8))
        , eye(QColor(0x3B, 0x2A, 0x20))
        , blush(QColor(0xFF, 0x8F, 0xA3))
        , muzzle(QColor(0xFF, 0xEE, 0xD8))
        , plate(QColor(0x27, 0x28, 0x30))
        , plateEdge(QColor(0x16, 0x17, 0x1D))
        , cap(QColor(0x4A, 0x4C, 0x58))
        , capPressed(base)
        , capEdge(QColor(0x33, 0x35, 0x3F))
        , legend(QColor(0xC9, 0xCC, 0xD8))
        , legendPressed(shade(base, -110))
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

// ---------------------------------------------------------------------------
// Keyboard geometry lookups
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
            const QRectF r = capRect(cap);
            m.insert(cap.vk, r.center());
        }
        return m;
    }();
    return map;
}

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

void drawKeyboard(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const QPointF o = keyboardOrigin();
    const qreal boardW = kBoardUnits * kPitch - kKeyGap;

    // Chassis.
    const QRectF plate(o.x() - 1.6, o.y() - 1.6,
                       boardW + 3.2, kRowCount * kPitch - kKeyGap + 3.2);
    p.setPen(QPen(pal.plateEdge, 1.2));
    p.setBrush(pal.plate);
    p.drawRoundedRect(plate, 2.6, 2.6);

    QFont font;
    font.setBold(true);

    for (const KeyCap &cap : keyCaps()) {
        const QRectF r = capRect(cap);
        const bool down = (cap.vk != 0) && f.pressedKeys.contains(cap.vk);

        // A depressed cap sinks into the plate: darker edge on the far side and
        // a hint of vertical squash.
        const QRectF face = down ? r.translated(0.0, 0.45) : r;

        p.setPen(QPen(down ? pal.capPressed : pal.capEdge, 0.9));
        p.setBrush(down ? pal.capPressed : pal.cap);
        p.drawRoundedRect(face, 1.1, 1.1);

        const QString legend = keyLegend(cap);
        if (legend.isEmpty())
            continue;

        // Legends are sized in canvas units; the painter's scale turns them
        // into device pixels, so a 4-unit glyph on a 2.2x window renders at
        // roughly 9 px.  Wide caps get smaller type so "Backspace" fits without
        // being squeezed to nothing.
        qreal size = (legend.size() == 1) ? 4.4 : 3.2;
        if (cap.w >= 1.4)
            size = 3.0;
        if (cap.w >= 2.0)
            size = 2.6;

        font.setPixelSize(qMax(2, qRound(size)));
        p.setFont(font);

        // If it still overflows, shrink until it fits.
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
    const qreal topR = r.width() * 0.5;   // fully domed at the top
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

void drawMouse(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const QPointF c = mouseCentreInternal();
    const QPainterPath body = mouseBodyPath(c);
    const QRectF box = body.boundingRect();

    p.setPen(QPen(pal.plateEdge, 1.2));
    p.setBrush(pal.plate);
    p.drawPath(body);

    // Buttons are drawn as two separate caps with the scroll wheel in the gap
    // between them.  A single split line reads as a keyhole the moment the paw
    // covers part of it; two distinct caps read as a mouse at any size.
    const qreal wheelHalfW = 2.3;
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
    p.setPen(QPen(pal.plateEdge, 0.7));
    p.setBrush(Qt::NoBrush);
    p.drawRect(leftCap);
    p.drawRect(rightCap);

    // Scroll wheel, sitting in the gap between the two caps.
    const QRectF wheel(cx - wheelHalfW, box.top() + 3.0, wheelHalfW * 2.0, 8.5);
    p.setPen(QPen(pal.plateEdge, 0.8));
    p.setBrush(f.mouseButtons[MBtnMiddle] ? pal.capPressed : pal.cap);
    p.drawRoundedRect(wheel, 1.8, 1.8);

    // Body outline last, so nothing paints over it.
    p.setPen(QPen(pal.plateEdge, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(body);
}

// ---------------------------------------------------------------------------
// The cat
// ---------------------------------------------------------------------------

void drawTail(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const qreal sway = std::sin(f.time * 1.6) * 3.0;

    QPainterPath tail;
    tail.moveTo(48.0, 80.0);
    tail.cubicTo(28.0 + sway, 82.0, 12.0 + sway, 68.0, 22.0 + sway, 50.0);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.outline, 8.0, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
    p.setPen(QPen(pal.body, 4.8, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
}

void drawEar(QPainter &p, const Palette &pal, const QPointF &a, const QPointF &b,
             const QPointF &c)
{
    const QPointF centroid((a.x() + b.x() + c.x()) / 3.0,
                           (a.y() + b.y() + c.y()) / 3.0);

    p.setPen(QPen(pal.outline, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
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

void drawHappyEye(QPainter &p, const QPointF &c, const Palette &pal)
{
    QPainterPath path;
    path.moveTo(c.x() - 6.0, c.y() + 2.5);
    path.quadTo(c.x(), c.y() - 7.0, c.x() + 6.0, c.y() + 2.5);
    p.setPen(QPen(pal.eye, 2.4, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

void drawMouth(QPainter &p, const PetFrame &f, const Palette &pal)
{
    constexpr qreal cx = kHeadX;
    constexpr qreal my = 49.5;

    switch (f.mood) {
    case Mood::Happy: {
        QPainterPath smile;
        smile.moveTo(cx - 5.5, my - 1.0);
        smile.quadTo(cx, my + 7.5, cx + 5.5, my - 1.0);
        smile.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x7A, 0x33, 0x3A));
        p.drawPath(smile);

        QPainterPath tongue;
        tongue.moveTo(cx - 3.2, my + 3.4);
        tongue.quadTo(cx, my + 7.6, cx + 3.2, my + 3.4);
        tongue.quadTo(cx, my + 2.0, cx - 3.2, my + 3.4);
        p.setBrush(QColor(0xFF, 0x8F, 0xA3));
        p.drawPath(tongue);
        break;
    }
    case Mood::Surprised:
        p.setPen(QPen(pal.eye, 1.6));
        p.setBrush(QColor(0x7A, 0x33, 0x3A));
        p.drawEllipse(QPointF(cx, my + 2.0), 2.6, 3.3);
        break;

    default: {
        // The classic cat "omega".
        QPainterPath w;
        w.moveTo(cx - 5.0, my);
        w.cubicTo(cx - 3.4, my + 4.4, cx - 1.3, my + 4.4, cx, my + 1.1);
        w.cubicTo(cx + 1.3, my + 4.4, cx + 3.4, my + 4.4, cx + 5.0, my);
        p.setPen(QPen(pal.eye, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(w);
        break;
    }
    }
}

void drawCat(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const qreal bob = f.breath * 0.9;
    const QPointF head(kHeadX, kHeadY + bob);

    // Body first: a shoulder blob that the keyboard will cover from the chest
    // down.
    QPainterPath bodyPath;
    bodyPath.addEllipse(QPointF(kHeadX, 68.0 + bob), 29.0, 26.0);
    p.setPen(QPen(pal.outline, 2.4));
    p.setBrush(pal.bodyDark);
    p.drawPath(bodyPath);

    // Ears, tucked behind the head so their bases are hidden.
    const qreal droop = (f.mood == Mood::Happy) ? -2.5 : 0.0;
    const qreal tilt = std::sin(f.time * 1.3) * 1.2;
    drawEar(p, pal, QPointF(kHeadX - 23.0, head.y() - 8.0),
            QPointF(kHeadX - 14.0 + tilt, head.y() - 32.0 + droop),
            QPointF(kHeadX - 1.0, head.y() - 13.0));
    drawEar(p, pal, QPointF(kHeadX + 23.0, head.y() - 8.0),
            QPointF(kHeadX + 14.0 + tilt, head.y() - 32.0 + droop),
            QPointF(kHeadX + 1.0, head.y() - 13.0));

    // Head.
    QRadialGradient grad(QPointF(head.x() - 8.0, head.y() - 10.0), 46.0);
    grad.setColorAt(0.00, shade(pal.body, 32));
    grad.setColorAt(0.62, pal.body);
    grad.setColorAt(1.00, pal.bodyDark);

    p.setPen(QPen(pal.outline, 2.4));
    p.setBrush(grad);
    p.drawEllipse(head, kHeadRx, kHeadRy);

    // Muzzle.
    p.setPen(Qt::NoPen);
    p.setBrush(pal.muzzle);
    p.drawEllipse(QPointF(head.x(), head.y() + 9.0), 15.0, 11.0);

    // Blush.
    QColor blush = pal.blush;
    blush.setAlpha(f.mood == Mood::Happy ? 130 : 78);
    p.setBrush(blush);
    p.drawEllipse(QPointF(head.x() - 22.0, head.y() + 8.0), 6.5, 4.2);
    p.drawEllipse(QPointF(head.x() + 22.0, head.y() + 8.0), 6.5, 4.2);

    // Eyes.
    const qreal eyeY = head.y() - 3.0;
    const qreal eyeLx = head.x() - 12.0;
    const qreal eyeRx = head.x() + 12.0;

    if (f.mood == Mood::Happy) {
        drawHappyEye(p, QPointF(eyeLx, eyeY), pal);
        drawHappyEye(p, QPointF(eyeRx, eyeY), pal);
    } else {
        qreal rx = 6.2;
        qreal ry = 7.4;
        if (f.mood == Mood::Surprised || f.mood == Mood::Drag) {
            rx *= 1.22;
            ry *= 1.22;
        }
        ry = qMax(0.8, ry * (1.0 - f.blink));
        drawOpenEye(p, QPointF(eyeLx, eyeY), rx, ry, f.gaze, pal);
        drawOpenEye(p, QPointF(eyeRx, eyeY), rx, ry, f.gaze, pal);
    }

    // Nose.
    QPainterPath nose;
    nose.moveTo(head.x() - 3.0, head.y() + 5.0);
    nose.lineTo(head.x() + 3.0, head.y() + 5.0);
    nose.quadTo(head.x(), head.y() + 9.0, head.x() - 3.0, head.y() + 5.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xE0, 0x6C, 0x7A));
    p.drawPath(nose);

    drawMouth(p, f, pal);

    // Short whiskers, mirrored about the head's centre line.
    QColor whisker = pal.outline;
    whisker.setAlpha(140);
    p.setPen(QPen(whisker, 1.2, Qt::SolidLine, Qt::RoundCap));
    const QPointF whiskers[2][2] = {
        {QPointF(head.x() - 24.0, head.y() + 6.0), QPointF(head.x() - 38.0, head.y() + 3.0)},
        {QPointF(head.x() - 24.0, head.y() + 11.0), QPointF(head.x() - 38.0, head.y() + 13.0)},
    };
    for (const auto &seg : whiskers) {
        p.drawLine(seg[0], seg[1]);
        p.drawLine(QPointF(2.0 * head.x() - seg[0].x(), seg[0].y()),
                   QPointF(2.0 * head.x() - seg[1].x(), seg[1].y()));
    }
}

// ---------------------------------------------------------------------------
// Paws
// ---------------------------------------------------------------------------

// The paws are drawn straight onto the hardware with no visible forearm.  That
// is how these overlays are always drawn: an anatomically correct arm crossing
// the keycaps just muddies a board that has to stay legible at a glance.
//
// `scale` exists because one paw size cannot suit both: a paw has to be small
// enough to leave a keycap readable, and large enough to look like it is
// actually holding a mouse.
void drawPaw(QPainter &p, const QPointF &c, qreal press, const Palette &pal,
             qreal scale = 1.0)
{
    // Pressing squashes the paw and drops it a touch, which is what sells the
    // "hit the key" motion at this size.
    const QPointF at(c.x(), c.y() + press * 1.4 * scale);
    const qreal rx = (5.0 + press * 0.5) * scale;
    const qreal ry = (4.6 - press * 1.1) * scale;

    p.setPen(QPen(pal.outline, 1.8));
    p.setBrush(pal.body);
    p.drawEllipse(at, rx, ry);

    // Two toe creases.
    QColor crease = pal.outline;
    crease.setAlpha(110);
    p.setPen(QPen(crease, 0.9, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(at.x() - 1.6 * scale, at.y() - ry + 0.8 * scale),
               QPointF(at.x() - 1.6 * scale, at.y() + 0.2 * scale));
    p.drawLine(QPointF(at.x() + 1.6 * scale, at.y() - ry + 0.8 * scale),
               QPointF(at.x() + 1.6 * scale, at.y() + 0.2 * scale));

    p.setPen(QPen(pal.outline, 1.8));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(at, rx, ry);
}

// ---------------------------------------------------------------------------
// Speech bubble
// ---------------------------------------------------------------------------

void drawBubble(QPainter &p, const PetFrame &f)
{
    QFont font;
    font.setPixelSize(9); // canvas units, same space as the geometry

    const QFontMetricsF fm(font);
    const QString text = fm.elidedText(f.bubble, Qt::ElideRight, 68.0);
    const qreal textW = qMin(fm.horizontalAdvance(text), 68.0);
    const qreal w = qBound(24.0, textW + 10.0, 76.0);
    const qreal h = 16.0;

    // Top-right corner: the only genuinely empty part of the scene, and still
    // adjacent to the cat's head so the tail can point at it.
    const qreal x = kCanvasW - w - 6.0;
    const qreal y = 7.0;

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

QPointF PetRenderer::mouseCentre()
{
    return mouseCentreInternal();
}

QPointF PetRenderer::leftPawRestPosition()
{
    // Resting on the home row under the F key, which is where a left hand
    // would sit.
    return keyCentreMap().value(0x46, QPointF(41.4, kKbY + 2.5 * kPitch));
}

bool PetRenderer::hasKey(quint32 vk)
{
    return keyCentreMap().contains(vk);
}

QPointF PetRenderer::keyCentre(quint32 vk)
{
    return keyCentreMap().value(vk, leftPawRestPosition());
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

    // Contact shadow, so the desk reads as sitting on the desktop rather than
    // floating in it.
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 34));
    painter.drawRoundedRect(QRectF(1.0, 74.0, kCanvasW - 6.0, 38.0), 9.0, 9.0);

    const QPointF rightPaw = mouseCentreInternal() + frame.rightPawOffset
                             + QPointF(0.0, 3.0); // sit low, caps stay clear

    // Back to front: the cat sits behind the desk, so the desk paints over its
    // chest, and the paws come back over the top of the desk.
    drawCat(painter, frame, pal);
    drawTail(painter, frame, pal);

    drawKeyboard(painter, frame, pal);
    drawMouse(painter, frame, pal);

    drawPaw(painter, frame.leftPaw, frame.leftPawPress, pal);
    drawPaw(painter, rightPaw, frame.rightPawPress, pal, 1.5);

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
        render(p, canvas.size(), frame);
    }

    // render() letterboxes a 180 x 118 canvas into a square, so the head's
    // canvas coordinates have to be mapped through the same transform.
    const qreal scale = big / kCanvasW;
    const qreal offsetY = (big - kCanvasH * scale) / 2.0;
    const QRectF headRect(32.0 * scale, offsetY, 70.0 * scale, 70.0 * scale);

    const QPixmap cropped = canvas.copy(headRect.toRect());
    return QIcon(cropped.scaled(size, size, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation));
}

} // namespace pet
