/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "pageshapes.h"

#include <QLineF>
#include <QPolygonF>

namespace {

QString number(double value)
{
    return QString::number(value, 'f', 4);
}

QString colorName(const QColor &color)
{
    if (!color.isValid() || color.alpha() == 0)
        return QString("none");
    return color.name(color.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb);
}

bool readColor(QString text, QColor &color)
{
    text.remove('"');
    color = text == QLatin1String("none") ? QColor() : QColor(text);
    return color.isValid() || text == QLatin1String("none");
}

QPointF onPage(const QPointF &point, const QSizeF &page)
{
    return QPointF(point.x() * page.width(), point.y() * page.height());
}

/* start, tip, direction and the end of the shaft of an arrow */
struct ArrowLines
{
    QPointF from, to, along, across, neck;
    double  half = 0.0;                     // half width of the head

    ArrowLines(const PageShape &shape, const QSizeF &page, double dotsPerInch)
        : from(onPage(shape.from, page)), to(onPage(shape.to, page))
    {
        const double length = QLineF(from, to).length();
        along  = length > 0.0 ? (to - from) / length : QPointF(1.0, 0.0);
        across = QPointF(-along.y(), along.x());
        half   = shape.size * dotsPerInch / 2.0;
        neck   = to - along * qMin(half * 2.0, length * 0.8);
    }
};

} // namespace

bool PageShape::read(const QStringList &words, PageShape &shape)
{
    PageShape result;
    if (words.size() < 5)
        return false;
    if (words[0] == QLatin1String("RECTANGLE"))
        result.kind = Rectangle;
    else if (words[0] != QLatin1String("ARROW"))
        return false;

    double values[4];
    bool ok = true;
    for (int i = 0; i < 4 && ok; i++)
        values[i] = words[i + 1].toDouble(&ok);
    if (!ok)
        return false;
    result.from = QPointF(values[0], values[1]);
    result.to   = QPointF(values[2], values[3]);

    for (int i = 5; i < words.size(); i++) {
        const QString &word = words[i];
        if (word == QLatin1String("BEHIND")) {
            result.behind = true;
        } else if (word == QLatin1String("SIZE") && i + 1 < words.size()) {
            result.size = words[++i].toDouble(&ok);
            ok &= result.size > 0.0;
        } else if (word == QLatin1String("LINE") && i + 2 < words.size()) {
            const bool color = readColor(words[++i], result.line);
            result.lineWidth = words[++i].toDouble(&ok);
            ok &= color && result.lineWidth >= 0.0;
        } else if (word == QLatin1String("FILL") && i + 1 < words.size()) {
            ok = readColor(words[++i], result.fill);
        } else {
            ok = false;
        }
        if (!ok)
            return false;
    }
    shape = result;
    return true;
}

QString PageShape::text() const
{
    QStringList words;
    words << (kind == Arrow ? "ARROW" : "RECTANGLE")
          << number(from.x()) << number(from.y()) << number(to.x()) << number(to.y());
    if (kind == Arrow)
        words << "SIZE" << number(size);
    words << "LINE" << '"' + colorName(line) + '"' << number(lineWidth) << "FILL" << '"' + colorName(fill) + '"';
    if (behind)
        words << "BEHIND";
    return words.join(' ');
}

QPainterPath PageShape::path(const QSizeF &page, double dotsPerInch) const
{
    QPainterPath result;
    if (kind == Rectangle) {
        result.addRect(QRectF(onPage(from, page), onPage(to, page)).normalized());
        return result;
    }
    const ArrowLines arrow(*this, page, dotsPerInch);
    const QPointF head  = arrow.across * arrow.half;
    const QPointF shaft = head * 0.4;
    result.addPolygon(QPolygonF() << arrow.from + shaft << arrow.neck + shaft << arrow.neck + head << arrow.to
                                  << arrow.neck - head << arrow.neck - shaft << arrow.from - shaft);
    result.closeSubpath();
    return result;
}

QPointF PageShape::headCorner(const QSizeF &page, double dotsPerInch) const
{
    const ArrowLines arrow(*this, page, dotsPerInch);
    return arrow.neck + arrow.across * arrow.half;
}
