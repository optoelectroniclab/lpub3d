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
 * Outline of a part of a rendered image. This only depends on Qt GUI classes.
 *
 * The part is found in a second image with the same camera where the part is
 * blue and everything else is white. Therefore only its visible area is
 * outlined.
 *
 ***************************************************************************/

#ifndef IMAGEOUTLINE_H
#define IMAGEOUTLINE_H

#include <QColor>
#include <QImage>
#include <QPoint>
#include <QPointF>

namespace ImageOutline
{
    /* LDraw colours of the image for the mask */
    enum { HighlightedColour = 1, OtherColour = 15 };

    /* Visible area of the blue part: white pixels in a grey scale image */
    QImage mask(const QImage &render);

    /* Point of the white area that is nearest to its centre, as a fraction of the image size */
    QPointF visibleCenter(const QImage &mask, const QPointF &defaultValue);

    /*
     * Transparent image with an outline around the white area of the mask. The line is outside of
     * the area and has a narrow light border to be visible on any background. The image is larger
     * than the mask, offset is the position relative to the mask. Null if the area is empty.
     *
     * thickness - line width in pixels
     */
    QImage outline(const QImage &mask, const QColor &color, qreal thickness, QPoint &offset);
}

#endif // IMAGEOUTLINE_H
