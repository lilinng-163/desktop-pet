#include "PetRenderer.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>
#include <QRectF>

#include <cmath>

namespace pet {

namespace {

constexpr qreal kPi = 3.14159265358979323846;

// Canvas geometry.  The pet is authored once in these units and scaled to fit
// whatever the window happens to be.
constexpr qreal kCanvasW = 120.0;
constexpr qreal kCanvasH = 145.0;

// Pet-local origin inside the canvas: the 100 x 110 body box.
constexpr qreal kPetOx = 10.0;
constexpr qreal kPetOy = 35.0;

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
    QColor belly;
    QColor outline;
    QColor earInner;
    QColor eye;
    QColor blush;
    QColor muzzle;

    explicit Palette(const QColor &base)
        : body(base)
        , bodyDark(shade(base, -38))
        , belly(shade(base, 58))
        , outline(shade(base, -104))
        , earInner(QColor(0xF7, 0x9E, 0xA8))
        , eye(QColor(0x3B, 0x2A, 0x20))
        , blush(QColor(0xFF, 0x8F, 0xA3))
        , muzzle(QColor(0xFF, 0xEE, 0xD8))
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

// p moved `t` of the way towards target.
QPointF toward(const QPointF &p, const QPointF &target, qreal t)
{
    return p + (target - p) * t;
}

// ---------------------------------------------------------------------------
// Body parts
// ---------------------------------------------------------------------------

void drawGround(QPainter &p, const PetFrame &f)
{
    const qreal shrink = 1.0 - f.hop * 0.25;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, int(46 * shrink)));
    p.drawEllipse(QPointF(50.0, 103.0), 27.0 * shrink, 5.0 * (1.0 - f.hop * 0.3));
}

void drawTail(QPainter &p, const PetFrame &f, const Palette &pal)
{
    // A slow sway.  Faster and wider when the pet is excited or walking.
    qreal speed = 1.6;
    qreal width = 5.0;
    if (f.mood == Mood::Happy) {
        speed = 5.5;
        width = 9.0;
    } else if (f.mood == Mood::Walk) {
        speed = 3.0;
        width = 6.5;
    }

    const qreal sway = std::sin(f.time * speed) * width;

    QPainterPath tail;
    tail.moveTo(70.0, 88.0);
    tail.cubicTo(94.0 + sway, 96.0 + sway * 0.4,
                 102.0 + sway * 1.2, 66.0 - sway * 0.5,
                 84.0 + sway * 1.6, 50.0 - sway * 0.9);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pal.outline, 9.0, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
    p.setPen(QPen(pal.body, 5.5, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(tail);
}

void drawEar(QPainter &p, const Palette &pal,
             qreal ax, qreal ay, qreal bx, qreal by, qreal cx, qreal cy)
{
    const QPointF a(ax, ay), b(bx, by), c(cx, cy);
    const QPointF centroid((ax + bx + cx) / 3.0, (ay + by + cy) / 3.0);

    p.setPen(QPen(pal.outline, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(pal.body);
    p.drawPath(triangle(a, b, c));

    p.setPen(Qt::NoPen);
    p.setBrush(pal.earInner);
    p.drawPath(triangle(toward(a, centroid, 0.34),
                        toward(b, centroid, 0.28),
                        toward(c, centroid, 0.34)));
}

void drawEars(QPainter &p, const PetFrame &f, const Palette &pal)
{
    // Ear position is the cheapest way to telegraph mood: up and alert, or
    // folded down for sleep.
    qreal drop = 0.0;
    switch (f.mood) {
    case Mood::Sleep:     drop =  7.0; break;
    case Mood::Happy:     drop = -4.0; break;
    case Mood::Surprised: drop = -6.0; break;
    default:              drop =  0.0; break;
    }
    const qreal tilt = std::sin(f.time * 1.3) * 1.6;

    drawEar(p, pal, 24.0, 47.0 + drop * 0.5, 31.0 + tilt, 19.0 + drop, 48.0, 41.0);
    drawEar(p, pal, 76.0, 47.0 + drop * 0.5, 69.0 + tilt, 19.0 + drop, 52.0, 41.0);
}

void drawBody(QPainter &p, const PetFrame &f, const Palette &pal)
{
    // Breathing squashes vertically and bulges horizontally.
    const qreal rx = 31.0 + f.breath * 0.7;
    const qreal ry = 34.0 - f.breath * 1.3;

    QPainterPath bodyPath;
    bodyPath.addEllipse(QPointF(50.0, 68.0), rx, ry);

    QRadialGradient grad(QPointF(42.0, 48.0), 82.0);
    grad.setColorAt(0.00, shade(pal.body, 32));
    grad.setColorAt(0.62, pal.body);
    grad.setColorAt(1.00, pal.bodyDark);

    p.setPen(QPen(pal.outline, 2.6));
    p.setBrush(grad);
    p.drawPath(bodyPath);

    // Belly patch, clipped so it can never bulge past the silhouette.
    p.save();
    p.setClipPath(bodyPath);
    p.setPen(Qt::NoPen);
    QColor belly = pal.belly;
    belly.setAlpha(155);
    p.setBrush(belly);
    p.drawEllipse(QPointF(50.0, 90.0), 19.0, 11.0);
    p.restore();
}

void drawFeet(QPainter &p, const PetFrame &f, const Palette &pal)
{
    qreal leftY = 99.0;
    qreal rightY = 99.0;
    if (f.mood == Mood::Walk) {
        leftY -= std::sin(f.walkPhase) * 3.4;
        rightY -= std::sin(f.walkPhase + kPi) * 3.4;
    }

    p.setPen(QPen(pal.outline, 2.2));
    p.setBrush(pal.body);
    p.drawEllipse(QPointF(37.0, leftY), 9.5, 6.0);
    p.drawEllipse(QPointF(63.0, rightY), 9.5, 6.0);
}

void drawPaws(QPainter &p, const PetFrame &f, const Palette &pal)
{
    qreal lift = 0.0;
    if (f.mood == Mood::Drag || f.mood == Mood::Happy)
        lift = -6.0;

    p.setPen(QPen(pal.outline, 2.2));
    p.setBrush(pal.body);
    p.drawEllipse(QPointF(20.0, 78.0 + lift), 7.0, 7.5);
    p.drawEllipse(QPointF(80.0, 78.0 + lift), 7.0, 7.5);
}

void drawOpenEye(QPainter &p, const QPointF &c, qreal rx, qreal ry,
                 const QPointF &gaze, const Palette &pal)
{
    p.setPen(Qt::NoPen);
    p.setBrush(pal.eye);
    p.drawEllipse(c, rx, ry);

    // Catchlight drifts with the real cursor, which is what makes the pet feel
    // like it is watching you rather than staring through you.
    const QPointF h(c.x() - rx * 0.30 + gaze.x() * rx * 0.34,
                    c.y() - ry * 0.34 + gaze.y() * ry * 0.34);
    p.setBrush(QColor(0xFF, 0xFF, 0xFF, 235));
    p.drawEllipse(h, rx * 0.30, ry * 0.26);

    p.setBrush(QColor(0xFF, 0xFF, 0xFF, 140));
    p.drawEllipse(QPointF(c.x() + rx * 0.30, c.y() + ry * 0.36), rx * 0.16, ry * 0.14);
}

// Happy, content eyes: an upward-bulging arc (the classic "^ ^").
void drawHappyEye(QPainter &p, const QPointF &c, const Palette &pal)
{
    QPainterPath path;
    path.moveTo(c.x() - 7.0, c.y() + 3.0);
    path.quadTo(c.x(), c.y() - 8.0, c.x() + 7.0, c.y() + 3.0);
    p.setPen(QPen(pal.eye, 2.6, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

// Sleepy eyes: a gentle downward-bulging arc.
void drawSleepEye(QPainter &p, const QPointF &c, const Palette &pal)
{
    QPainterPath path;
    path.moveTo(c.x() - 6.5, c.y() - 2.0);
    path.quadTo(c.x(), c.y() + 5.5, c.x() + 6.5, c.y() - 2.0);
    p.setPen(QPen(pal.eye, 2.4, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

void drawMouth(QPainter &p, const PetFrame &f, const Palette &pal)
{
    switch (f.mood) {
    case Mood::Happy: {
        QPainterPath smile;
        smile.moveTo(43.0, 73.5);
        smile.quadTo(50.0, 84.0, 57.0, 73.5);
        smile.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x7A, 0x33, 0x3A));
        p.drawPath(smile);

        QPainterPath tongue;
        tongue.moveTo(46.5, 79.5);
        tongue.quadTo(50.0, 85.0, 53.5, 79.5);
        tongue.quadTo(50.0, 77.6, 46.5, 79.5);
        p.setBrush(QColor(0xFF, 0x8F, 0xA3));
        p.drawPath(tongue);
        break;
    }
    case Mood::Surprised:
        p.setPen(QPen(pal.eye, 1.8));
        p.setBrush(QColor(0x7A, 0x33, 0x3A));
        p.drawEllipse(QPointF(50.0, 77.0), 3.0, 3.8);
        break;

    case Mood::Sleep:
        p.setPen(QPen(pal.eye, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(47.0, 76.0), QPointF(53.0, 76.0));
        break;

    default: {
        // The classic cat "ω".
        QPainterPath w;
        w.moveTo(44.5, 73.0);
        w.cubicTo(46.2, 78.0, 48.6, 78.0, 50.0, 74.0);
        w.cubicTo(51.4, 78.0, 53.8, 78.0, 55.5, 73.0);
        p.setPen(QPen(pal.eye, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawPath(w);
        break;
    }
    }
}

void drawFace(QPainter &p, const PetFrame &f, const Palette &pal)
{
    constexpr qreal eyeY  = 58.0;
    constexpr qreal eyeLx = 36.0;
    constexpr qreal eyeRx = 64.0;

    // Muzzle.
    p.setPen(Qt::NoPen);
    p.setBrush(pal.muzzle);
    p.drawEllipse(QPointF(50.0, 70.0), 17.0, 12.5);

    // Blush.
    QColor blush = pal.blush;
    blush.setAlpha(f.mood == Mood::Happy ? 130 : 80);
    p.setBrush(blush);
    p.drawEllipse(QPointF(25.0, 70.0), 7.0, 4.5);
    p.drawEllipse(QPointF(75.0, 70.0), 7.0, 4.5);

    // Eyes.
    if (f.mood == Mood::Happy) {
        drawHappyEye(p, QPointF(eyeLx, eyeY), pal);
        drawHappyEye(p, QPointF(eyeRx, eyeY), pal);
    } else if (f.mood == Mood::Sleep) {
        drawSleepEye(p, QPointF(eyeLx, eyeY), pal);
        drawSleepEye(p, QPointF(eyeRx, eyeY), pal);
    } else {
        qreal rx = 6.6;
        qreal ry = 8.0;
        if (f.mood == Mood::Surprised || f.mood == Mood::Drag) {
            rx *= 1.22;
            ry *= 1.22;
        }
        // Blinking squashes the eye vertically; never all the way to zero, or
        // the shape degenerates.
        ry = qMax(0.8, ry * (1.0 - f.blink));

        drawOpenEye(p, QPointF(eyeLx, eyeY), rx, ry, f.gaze, pal);
        drawOpenEye(p, QPointF(eyeRx, eyeY), rx, ry, f.gaze, pal);
    }

    // Nose.
    QPainterPath nose;
    nose.moveTo(46.5, 68.0);
    nose.lineTo(53.5, 68.0);
    nose.quadTo(50.0, 72.5, 46.5, 68.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xE0, 0x6C, 0x7A));
    p.drawPath(nose);

    drawMouth(p, f, pal);

    // Whiskers, mirrored about x = 50.
    QColor whisker = pal.outline;
    whisker.setAlpha(150);
    p.setPen(QPen(whisker, 1.5, Qt::SolidLine, Qt::RoundCap));
    const QPointF whiskers[3][2] = {
        {QPointF(24.0, 64.0), QPointF(6.0, 60.0)},
        {QPointF(23.0, 69.0), QPointF(5.0, 69.0)},
        {QPointF(24.0, 74.0), QPointF(6.0, 78.0)},
    };
    for (const auto &seg : whiskers) {
        p.drawLine(seg[0], seg[1]);
        p.drawLine(QPointF(100.0 - seg[0].x(), seg[0].y()),
                   QPointF(100.0 - seg[1].x(), seg[1].y()));
    }
}

void drawSleepMarks(QPainter &p, const PetFrame &f)
{
    QFont font;
    font.setPixelSize(13);
    font.setBold(true);

    for (int i = 0; i < 3; ++i) {
        const qreal phase = std::fmod(f.time * 0.55 + i * 0.33, 1.0);
        const int alpha = int(std::sin(phase * kPi) * 200.0);
        if (alpha <= 6)
            continue;

        QColor c(0x5A, 0x6B, 0x8A);
        c.setAlpha(alpha);

        QFont scaled = font;
        scaled.setPixelSize(int(10.0 + phase * 6.0));
        p.setFont(scaled);
        p.setPen(c);
        p.drawText(QPointF(80.0 + phase * 14.0, 40.0 - phase * 26.0),
                   QStringLiteral("z"));
    }
}

void drawBubble(QPainter &p, const PetFrame &f)
{
    QFont font;
    font.setPixelSize(10);

    const QFontMetricsF fm(font);
    const QString text = fm.elidedText(f.bubble, Qt::ElideRight, 92.0);

    const qreal textW = qMin(fm.horizontalAdvance(text), 92.0);
    const qreal w = qBound(24.0, textW + 16.0, 108.0);
    const qreal h = 21.0;
    const qreal x = qBound(2.0, 60.0 - w / 2.0, 118.0 - w);
    const qreal y = 5.0;

    QPainterPath box;
    box.addRoundedRect(QRectF(x, y, w, h), 7.0, 7.0);

    // Little tail pointing down at the pet's head.
    QPainterPath tail;
    tail.moveTo(52.0, y + h - 1.0);
    tail.lineTo(61.0, y + h - 1.0);
    tail.lineTo(55.0, y + h + 7.0);
    tail.closeSubpath();

    const int alpha = int(240.0 * f.bubbleOpacity);
    p.setPen(QPen(QColor(0x8A, 0x6A, 0x4A, alpha), 1.6));
    p.setBrush(QColor(0xFF, 0xFF, 0xFF, alpha));
    p.drawPath(box.united(tail));

    p.setPen(QColor(0x4A, 0x36, 0x28, alpha));
    p.setFont(font);
    p.drawText(QRectF(x, y, w, h), Qt::AlignCenter, text);
}

} // namespace

// ---------------------------------------------------------------------------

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

    painter.save();
    painter.translate(kPetOx, kPetOy);

    // Everything that stays on the ground.
    drawGround(painter, frame);
    drawTail(painter, frame, pal);

    // Everything that lifts off it.
    painter.save();
    painter.translate(0.0, -frame.hop * 11.0 + frame.breath * 1.4);

    drawEars(painter, frame, pal);
    drawBody(painter, frame, pal);
    drawFeet(painter, frame, pal);
    drawFace(painter, frame, pal);
    drawPaws(painter, frame, pal);

    if (frame.mood == Mood::Sleep)
        drawSleepMarks(painter, frame);

    painter.restore(); // hop
    painter.restore(); // pet-local

    if (frame.bubbleOpacity > 0.01 && !frame.bubble.isEmpty())
        drawBubble(painter, frame);

    painter.restore();
}

QIcon PetRenderer::makeIcon(int size)
{
    if (size < 8)
        size = 8;

    // Render large, then crop to the head: at 16 px a full-body icon is an
    // unreadable orange speck, but a face still reads.
    const int factor = 4;
    const int big = size * factor;

    QPixmap canvas(big, big);
    canvas.fill(Qt::transparent);
    {
        QPainter p(&canvas);
        PetFrame frame;
        frame.time = 0.0;
        frame.breath = 0.0;
        frame.gaze = QPointF(0.0, 0.0);
        render(p, canvas.size(), frame);
    }

    // Fractions of the canvas derived from the layout above: the head box is
    // canvas x 30..90, y 69..140, and render() letterboxes a 120x145 canvas
    // into a square.
    const qreal scale = big / kCanvasH;
    const qreal offsetX = (big - kCanvasW * scale) / 2.0;
    const QRectF headRect(offsetX + 30.0 * scale,
                          offsetX + 69.0 * scale,
                          60.0 * scale,
                          60.0 * scale);

    const QPixmap cropped = canvas.copy(headRect.toRect());
    return QIcon(cropped.scaled(size, size, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation));
}

} // namespace pet
