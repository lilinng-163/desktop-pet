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
// This scene follows the Bongo Cat layout rather than a literal desk:
//
//   * one wide, soft silhouette for the cat -- head and body are a single blob
//     with no neck, its two ears cut into the top edge as an asymmetric pair
//     (a small rounded near ear, a big pointed far ear);
//   * two dot eyes and a tiny "omega" mouth, nothing else on the face.  No
//     blush, no whiskers, no nose -- at this size every extra mark turns the
//     face into mush;
//   * the face is turned to the LEFT, away from the viewer, with the far ear
//     doing most of the work of telling you which way it is looking;
//   * a plain desk edge running across the frame, with the cat behind it;
//   * a compact keyboard rotated in plane down in the lower right, and a mouse
//     pad over on the left, with one arm draped over the desk edge onto the
//     mouse.
// ---------------------------------------------------------------------------

namespace {

// ---------------------------------------------------------------------------
// Canvas
// ---------------------------------------------------------------------------

constexpr qreal kCanvasW = 260.0;
constexpr qreal kCanvasH = 152.0;

// The desk's back edge, and the boundary between the cat and everything else.
constexpr qreal kEdgeLx = -4.0;
constexpr qreal kEdgeLy = 70.0;
constexpr qreal kEdgeRx = 264.0;
constexpr qreal kEdgeRy = 106.0;

// ---------------------------------------------------------------------------
// Keyboard: its own local space, mapped onto a rotated quad.
//
// The rotation is what the reference does and it is the single biggest reason
// this reads as a drawn scene instead of a UI panel: an axis-aligned board
// looks like a spreadsheet, a tilted one looks like an object on a desk.
// ---------------------------------------------------------------------------

constexpr qreal kKeyPitch = 8.1;
constexpr qreal kKeyGap   = 0.95;
constexpr qreal kKeyDepth = 1.15;

constexpr qreal kBoardW = kBoardUnits * kKeyPitch - kKeyGap;
constexpr qreal kBoardH = kRowCount * kKeyPitch - kKeyGap;

QTransform boardTransform()
{
    static const QTransform transform = [] {
        const QPolygonF src{QPointF(0.0, 0.0), QPointF(kBoardW, 0.0),
                            QPointF(kBoardW, kBoardH), QPointF(0.0, kBoardH)};
        // Top edge shorter than the bottom one: the far side is further away.
        const QPolygonF dst{QPointF(112.0, 88.0), QPointF(252.0, 58.0),
                            QPointF(258.0, 106.0), QPointF(106.0, 140.0)};
        QTransform t;
        QTransform::quadToQuad(src, dst, t);
        return t;
    }();
    return transform;
}

// ---------------------------------------------------------------------------
// Mouse pad: same idea, a separate quad off to the left.
// ---------------------------------------------------------------------------

constexpr qreal kPadW = 90.0;
constexpr qreal kPadH = 42.0;

constexpr qreal kMouseW = 22.0;
constexpr qreal kMouseH = 26.0;
constexpr qreal kMouseDepth = 4.0;
constexpr qreal kPadMargin = 2.5;

QTransform padTransform()
{
    static const QTransform transform = [] {
        const QPolygonF src{QPointF(0.0, 0.0), QPointF(kPadW, 0.0),
                            QPointF(kPadW, kPadH), QPointF(0.0, kPadH)};
        const QPolygonF dst{QPointF(12.0, 86.0), QPointF(102.0, 74.0),
                            QPointF(112.0, 116.0), QPointF(22.0, 128.0)};
        QTransform t;
        QTransform::quadToQuad(src, dst, t);
        return t;
    }();
    return transform;
}

// ---------------------------------------------------------------------------
// Cat
// ---------------------------------------------------------------------------

// The blob is the whole cat, not just a head: the dome in the middle is the
// head, and the mass flowing off to either side is the shoulders and the far
// paw.  Reading it as one head is what produced the earlier bat-shaped mistake.
constexpr qreal kCatCx = 133.0;   // centre of the *face*
constexpr qreal kCatCy = 66.0;
constexpr qreal kCatTop = 30.0;   // where the head's dome tops out

constexpr qreal kEyeR = 3.7;

// One closed outline.  The ears are cut into the top edge rather than stuck on
// as separate triangles -- that is what makes it read as the character instead
// of as a circle with shapes on it.
QPainterPath catBodyPath()
{
    QPainterPath p;
    p.moveTo(52.0, 98.0);

    // Left shoulder rising into the head.
    p.cubicTo(48.0, 62.0, 78.0, 38.0, 104.0, 32.0);
    // Near ear: a small triangle.  Round joins on the pen keep it soft, the
    // way the character is drawn, without turning it into a hump.
    p.lineTo(116.0, 14.0);
    p.lineTo(127.0, 30.0);
    // The saddle between the ears.
    p.cubicTo(135.0, 32.0, 143.0, 31.0, 149.0, 24.0);
    // Far ear: taller, and the point that says "seen from the side".
    p.lineTo(163.0, 7.0);
    p.lineTo(177.0, 27.0);
    // Right flank, back down and out.
    p.cubicTo(200.0, 34.0, 220.0, 60.0, 214.0, 98.0);
    // The bottom is hidden behind the desk edge; only its rough shape matters.
    p.cubicTo(210.0, 128.0, 56.0, 128.0, 52.0, 98.0);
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
    QColor mouth;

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

    explicit Palette(const QColor &base)
        : body(base)
        , bodyEdge(shade(base, -122))
        , eye(QColor(0x2B, 0x2B, 0x2B))
        , mouth(QColor(0x2B, 0x2B, 0x2B))
        , plate(QColor(0xE8, 0xE9, 0xEE))
        , plateEdge(QColor(0x2B, 0x2B, 0x2B))
        , cap(QColor(0xFA, 0xFA, 0xFC))
        , capWall(QColor(0xC9, 0xCB, 0xD4))
        , capPressed(base)
        , capPressedWall(shade(base, -80))
        , capEdge(QColor(0x36, 0x36, 0x36))
        , legend(QColor(0x2B, 0x2B, 0x2B))
        , legendPressed(shade(base, -130))
        , pad(QColor(0xB9, 0xBB, 0xC3))
        , padStitch(QColor(0x93, 0x95, 0x9E))
    {
    }
};

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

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

} // namespace

// ---------------------------------------------------------------------------
// Keyboard geometry lookups (board space)
// ---------------------------------------------------------------------------

namespace {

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

// ---------------------------------------------------------------------------
// Keyboard
// ---------------------------------------------------------------------------

void drawKeyboard(QPainter &p, const PetFrame &f, const Palette &pal)
{
    QPainterPath plate;
    plate.addRoundedRect(QRectF(-1.7, -1.7, kBoardW + 3.4, kBoardH + 3.4), 3.0, 3.0);
    drawExtruded(p, plate, 3.0, pal.plate, pal.plateEdge, pal.plateEdge, 1.2);

    QFont font;
    font.setBold(true);

    for (const KeyCap &cap : keyCaps()) {
        const QRectF r = capRect(cap);
        const bool down = (cap.vk != 0) && f.pressedKeys.contains(cap.vk);

        // A depressed cap sinks: its face drops by the full depth and its front
        // wall vanishes, so it ends up flush with the chassis.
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
    drawExtruded(p, face, 2.6, pal.pad, pal.padStitch, pal.plateEdge, 1.1);

    QColor stitch = pal.padStitch;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(stitch, 0.9, Qt::DotLine));
    p.drawRoundedRect(QRectF(0.0, 0.0, kPadW, kPadH).adjusted(3.0, 3.0, -3.0, -3.0),
                      3.2, 3.2);
}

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

    drawExtruded(p, body, kMouseDepth, pal.cap, pal.capWall, pal.plateEdge, 1.0);

    // Two separate button caps with the wheel in the gap: a single split line
    // reads as a keyhole the moment the paw covers part of it.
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

    p.setPen(QPen(pal.plateEdge, 0.8));
    p.setBrush(Qt::NoBrush);
    p.drawRect(leftCap);
    p.drawRect(rightCap);

    const QRectF wheel(cx - wheelHalfW, box.top() + 2.6, wheelHalfW * 2.0, 7.6);
    p.setPen(QPen(pal.plateEdge, 0.8));
    p.setBrush(f.mouseButtons[MBtnMiddle] ? pal.capPressed : pal.capWall);
    p.drawRoundedRect(wheel, 1.6, 1.6);

    p.setPen(QPen(pal.plateEdge, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawPath(body);
}

// ---------------------------------------------------------------------------
// The cat
// ---------------------------------------------------------------------------

void drawCat(QPainter &p, const PetFrame &f, const Palette &pal)
{
    const qreal bob = f.breath * 0.9;
    const QPainterPath body = catBodyPath();

    p.save();
    p.translate(0.0, bob);

    p.setPen(QPen(pal.bodyEdge, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(body);

    // --- face -------------------------------------------------------------
    // Turned to the left: the eyes sit left of centre on the blob and the far
    // ear (drawn into the silhouette) confirms which way the head is facing.
    const qreal eyeY = kCatCy - 6.0;
    const qreal eyeLx = kCatCx - 17.0;
    const qreal eyeRx = kCatCx + 17.0;

    const bool happy = (f.mood == Mood::Happy);
    const bool wide = (f.mood == Mood::Surprised || f.mood == Mood::Drag);

    p.setPen(Qt::NoPen);
    p.setBrush(pal.eye);

    if (happy) {
        // Content: the eyes close into two little arcs.
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.eye, 2.4, Qt::SolidLine, Qt::RoundCap));
        for (qreal ex : {eyeLx, eyeRx}) {
            QPainterPath arc;
            arc.moveTo(ex - 5.0, eyeY + 2.0);
            arc.quadTo(ex, eyeY - 5.0, ex + 5.0, eyeY + 2.0);
            p.drawPath(arc);
        }
    } else {
        const qreal r = kEyeR * (wide ? 1.35 : 1.0)
                        * (1.0 - f.blink * 0.85);
        for (qreal ex : {eyeLx, eyeRx})
            p.drawEllipse(QPointF(ex, eyeY), r, qMax(0.6, r));

        // A single catchlight each, nudged by the real cursor so the cat still
        // feels like it is watching rather than staring through you.
        p.setBrush(QColor(0xFF, 0xFF, 0xFF, 235));
        const qreal hr = qMax(0.5, r * 0.34);
        p.drawEllipse(QPointF(eyeLx - r * 0.22 + f.gaze.x() * r * 0.35,
                              eyeY - r * 0.30 + f.gaze.y() * r * 0.35), hr, hr);
        p.drawEllipse(QPointF(eyeRx - r * 0.22 + f.gaze.x() * r * 0.35,
                              eyeY - r * 0.30 + f.gaze.y() * r * 0.35), hr, hr);
    }

    // --- mouth ------------------------------------------------------------
    // The little "omega" that stands in for the whole muzzle.
    // The mouth sits just left of the midpoint between the eyes, which is the
    // whole trick to making the face look turned rather than symmetrical.
    const qreal mx = kCatCx - 4.0;
    const qreal my = kCatCy + 10.0;
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.mouth, 2.0, Qt::SolidLine, Qt::RoundCap));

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

    p.restore();
}

// The arm draped over the desk edge onto the mouse.  Drawn in canvas space
// because it spans two coordinate systems: it starts on the cat and ends on
// the pad.
void drawArm(QPainter &p, const QPointF &from, const QPointF &to, qreal thickness,
             const Palette &pal)
{
    QPainterPath arm;
    arm.moveTo(from);
    arm.cubicTo(QPointF(from.x() - 10.0, from.y() + 22.0),
                QPointF(to.x() + 12.0, to.y() - 26.0), to);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.bodyEdge, thickness + 3.0, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(arm);
    p.setPen(QPen(pal.body, thickness, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(arm);
}

// ---------------------------------------------------------------------------
// Paws
// ---------------------------------------------------------------------------

void drawPaw(QPainter &p, const QPointF &c, qreal press, const Palette &pal,
             qreal scale = 1.0)
{
    const QPointF at(c.x(), c.y() + press * 1.3 * scale);
    const qreal rx = (4.9 + press * 0.5) * scale;
    const qreal ry = (5.0 - press * 1.1) * scale;

    p.setPen(QPen(pal.bodyEdge, 1.8));
    p.setBrush(pal.body);
    p.drawEllipse(at, rx, ry);

    QColor crease = pal.bodyEdge;
    crease.setAlpha(120);
    p.setPen(QPen(crease, 0.9, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(at.x() - 1.5 * scale, at.y() - ry + 0.8 * scale),
               QPointF(at.x() - 1.5 * scale, at.y() + 0.2 * scale));
    p.drawLine(QPointF(at.x() + 1.5 * scale, at.y() - ry + 0.8 * scale),
               QPointF(at.x() + 1.5 * scale, at.y() + 0.2 * scale));

    p.setPen(QPen(pal.bodyEdge, 1.8));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(at, rx, ry);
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

    // 1. The cat first, clipped to the region above the desk edge.  The clip
    //    is what actually cuts its lower half off -- without it the body shows
    //    through the gaps between the pad and the keyboard.
    {
        QPainterPath above;
        above.moveTo(kEdgeLx, kEdgeLy - 600.0);
        above.lineTo(kEdgeRx, kEdgeRy - 600.0);
        above.lineTo(kEdgeRx, kEdgeRy + 2.0);
        above.lineTo(kEdgeLx, kEdgeLy + 2.0);
        above.closeSubpath();

        painter.save();
        painter.setClipPath(above);
        drawCat(painter, frame, pal);
        painter.restore();
    }

    // 2. The desk edge, drawn across everything behind it.
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(pal.plateEdge, 2.6, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(kEdgeLx, kEdgeLy), QPointF(kEdgeRx, kEdgeRy));

    // 3. The mouse pad and its mouse.
    painter.save();
    painter.setWorldTransform(padTransform(), true);
    drawMousePad(painter, pal);
    drawMouse(painter, frame, pal, frame.mousePos);
    painter.restore();

    // Where the mouse's paw ends up, in canvas space.
    const QPointF mousePawCanvas = padTransform().map(frame.mousePos);

    // 4. The arm comes over the edge, then the paw lands on the mouse.  Split
    //    this way because the arm belongs to the cat and the paw to the pad.
    drawArm(painter, QPointF(62.0, 80.0),
            mousePawCanvas + QPointF(0.0, -2.0), 5.0, pal);

    painter.save();
    painter.setWorldTransform(padTransform(), true);
    drawPaw(painter, frame.mousePos + QPointF(0.0, 2.0), frame.rightPawPress, pal, 1.4);
    painter.restore();

    // 5. The keyboard, last of the hardware so it can overlap the pad's corner.
    painter.save();
    painter.setWorldTransform(boardTransform(), true);
    drawKeyboard(painter, frame, pal);
    drawPaw(painter, frame.leftPaw, frame.leftPawPress, pal);
    painter.restore();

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

    // render() letterboxes the canvas into a square, so the cat's head has to
    // be mapped through the same transform.
    const qreal scale = big / kCanvasW;
    const qreal offsetY = (big - kCanvasH * scale) / 2.0;
    const QRectF headRect(30.0 * scale, offsetY + 2.0 * scale,
                          132.0 * scale, 132.0 * scale);

    const QPixmap cropped = canvas.copy(headRect.toRect());
    return QIcon(cropped.scaled(size, size, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation));
}

} // namespace pet
