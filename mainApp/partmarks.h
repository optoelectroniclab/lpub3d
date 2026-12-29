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
 * Highlight single parts in the assembly image of the step that adds them:
 * with a frame around the visible area of the part, or moved aside with an
 * arrow to the position where the part belongs.
 *
 * The settings are lines directly before the line of the part:
 *
 *   0 !LPUB PART_FRAME TRUE
 *   0 !LPUB PART_OFFSET <x> <y> <z>     LDraw units, axes of the model
 *
 * Only the image of this step changes. The line of the part is not changed,
 * so the part is in its place in all later steps.
 *
 * The position in the image is known for the native renderer only, which
 * stores its camera in the assembly image (see Projection).
 *
 ***************************************************************************/

#ifndef PARTMARKS_H
#define PARTMARKS_H

#include <QImage>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVector>

#include "where.h"

class CsiItem;
class QAction;
class QColor;
class QMenu;
class Step;
class lcMatrix44;
class lcVector3;

/* A part of the step with a frame or an offset */
struct PartMark
{
    Where   where;                          // the line of the part
    QString line;                           // the line in the parts of the assembly
    QString shiftedLine;                    // the same with the offset
    bool    frame = false;
    double  offset[3] = { 0.0, 0.0, 0.0 };
    QImage  mask;                           // visible area in the assembly image

    // rotated like the model in the assembly image, LDraw axes
    double  position[3] = { 0.0, 0.0, 0.0 };
    double  axes[3][3] = {};                // directions of the axes of the model

    bool hasOffset() const { return offset[0] != 0.0 || offset[1] != 0.0 || offset[2] != 0.0; }
    bool isSet() const { return frame || hasOffset(); }
};

namespace PartMarks
{
    /* The position of points of the model in an image. The renderer stores it as a text of the image file. */
    class Projection
    {
    public:
        Projection() = default;
        static QString text(const lcMatrix44 &worldViewProjection, int width, int height, const QPoint &topLeft);
        static Projection read(const QString &imageFile);

        bool isValid() const { return mValid; }
        /* pixel of the image for a point with LDraw axes */
        QPointF map(const double point[3]) const;
        /* two points (LeoCAD axes) on the line of sight at a pixel */
        void ray(const QPointF &pixel, lcVector3 &start, lcVector3 &end) const;
        /* how much of the length of a direction (LDraw axes) is visible: 0 if it points to the viewer, 1 if across */
        double visibility(const double direction[3]) const;

    private:
        bool    mValid = false;
        float   mMatrix[16] = {};
        QSizeF  mSize;
        QPointF mTopLeft;
    };

    /* the name of the text in the image file */
    const char TextKey[] = "Projection";

    /* the settings of the part in this line, line and shiftedLine are empty */
    PartMark read(const Where &partLine);

    /* true for the lines with the settings */
    bool isMarkLine(const QString &line);

    /* write the settings of parts as one undo step */
    void write(QVector<PartMark> marks, const QString &undoName);

    /* returns the lines with the moved parts and sets shiftedLine */
    QStringList shiftedParts(const QStringList &parts, QVector<PartMark> &marks);

    /* add the frames and arrows to the assembly image */
    void addToAssembly(CsiItem *csiItem, const QVector<PartMark> &marks, const QColor &color, qreal thickness);

    /* add the actions for the part at this position to the context menu of the assembly */
    void addToMenu(QMenu &menu, CsiItem *csiItem, const QPointF &position);

    /* returns true if the action was created by addToMenu, and performs it */
    bool trigger(QAction *action);

    /* switch the frame or offset of the parts in these lines on, or off if all have it */
    void toggleFrame(const QVector<Where> &partLines);
    void toggleOffset(Step *step, const QVector<Where> &partLines);
}

#endif // PARTMARKS_H
