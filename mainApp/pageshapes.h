/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

/****************************************************************************
 *
 * Arrows and rectangles that the user adds to a page:
 *
 *   0 !LPUB INSERT SHAPE ARROW     <x1> <y1> <x2> <y2> SIZE <head> LINE "<color>" <width> FILL "<color>" [BEHIND]
 *   0 !LPUB INSERT SHAPE RECTANGLE <x1> <y1> <x2> <y2> LINE "<color>" <width> FILL "<color>" [BEHIND]
 *
 * x y    - from the start to the tip of the arrow, or two corners. Parts of the page width and height.
 * SIZE   - width of the arrow head, inches
 * LINE   - color and width of the outline, inches. No outline with the width 0.
 * FILL   - color inside of the outline, "none" for no filling
 * BEHIND - behind the steps and everything else on the page
 *
 * Colors are #RRGGBB or #AARRGGBB. This unit does not depend on the application,
 * see pageshapeitem.h for the objects on the page.
 *
 ***************************************************************************/

#ifndef PAGESHAPES_H
#define PAGESHAPES_H

#include <QColor>
#include <QPainterPath>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QStringList>

struct PageShape
{
    enum Kind { Arrow, Rectangle };

    Kind    kind      = Arrow;
    QPointF from      = QPointF(0.4, 0.4);
    QPointF to        = QPointF(0.6, 0.6);
    double  size      = 0.4;
    QColor  line      = Qt::black;
    double  lineWidth = 0.03;
    QColor  fill;                           // invalid: not filled
    bool    behind    = false;

    bool isFilled() const { return fill.isValid() && fill.alpha() > 0; }

    /* the words after INSERT SHAPE, false if they are not correct */
    static bool read(const QStringList &words, PageShape &shape);
    QString text() const;

    /* the outline on a page with this size in pixels */
    QPainterPath path(const QSizeF &page, double dotsPerInch) const;

    /* the corner of the arrow head, to change its size */
    QPointF headCorner(const QSizeF &page, double dotsPerInch) const;
};

#endif // PAGESHAPES_H
