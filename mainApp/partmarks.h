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
 *   0 !LPUB PART_OFFSET <x> <y> <z> TRANSPARENCY <0..100>    LDraw units, axes of the model
 *
 * A part that is moved aside is also shown in its place with this transparency: 0 is
 * opaque, 100 (also without the word) is invisible. The frame is always at the place
 * of the part, not around the part that is moved aside.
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
class lcPiece;
class lcVector3;

/* A part of the step with a frame or an offset */
struct PartMark
{
    Where   where;                          // the line of the part
    QString line;                           // the line in the parts of the assembly
    QString shiftedLine;                    // the same with the offset
    bool    frame = false;
    double  offset[3] = { 0.0, 0.0, 0.0 };
    double  transparency = 100.0;           // percent, of the part in its place if there is an offset
    QImage  mask;                           // visible area in the assembly image
    QImage  placeMask;                      // visible area in its place, if the part is moved aside

    // rotated like the model in the assembly image, LDraw axes
    double  position[3] = { 0.0, 0.0, 0.0 };
    double  axes[3][3] = {};                // directions of the axes of the model

    bool hasOffset() const { return offset[0] != 0.0 || offset[1] != 0.0 || offset[2] != 0.0; }
    bool showsPlace() const { return hasOffset() && transparency < 100.0; }
    /* the image needs the area of the part in its place */
    bool needsPlace() const { return hasOffset() && (transparency < 100.0 || frame); }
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
        static Projection fromText(const QString &text);

        bool isValid() const { return mValid; }
        /* pixel of the image for a point with LDraw axes */
        QPointF map(const double point[3]) const;
        /* two points (LeoCAD axes) on the line of sight at a pixel */
        void ray(const QPointF &pixel, lcVector3 &start, lcVector3 &end) const;
        /* how much of the length of a direction (LDraw axes) is visible: 0 if it points to the viewer, 1 if across */
        double visibility(const double direction[3]) const;
        /* pixel of this image for the first pixel of another image with the same camera */
        QPoint origin(const Projection &other) const;
        /* the size of the complete view, the camera looks at its middle, and its first pixel that is in the image */
        QSizeF viewSize() const { return mSize; }
        QPointF topLeft() const { return mTopLeft; }
        /* the text for an image that starts at this pixel */
        QString shifted(const QPoint &origin) const;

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

    /* the line of a part of the 3D viewer in the model file of the step, -1 if this is not certain */
    int partLine(Step *step, const lcPiece *piece);

    /* true for the lines with the settings */
    bool isMarkLine(const QString &line);

    /* write the settings of parts as one undo step */
    void write(QVector<PartMark> marks, const QString &undoName);

    /* returns the lines with the moved parts and sets shiftedLine */
    QStringList shiftedParts(const QStringList &parts, QVector<PartMark> &marks);

    /*
     * Adds the parts in their place to the lines, for a second image of the assembly. Only the parts
     * with this transparency. The added lines are returned in placeLines.
     */
    QStringList partsInPlace(const QStringList &parts, const QVector<PartMark> &marks, double transparency, QStringList &placeLines);

    /*
     * Shows the differences between the last two images transparently in the first image. All are files with
     * a projection. The first file is written again, it is larger if the parts are outside of the image.
     */
    bool blend(const QString &imageFile, const QString &originalFile, const QString &placeFile, double transparency);

    /* add the frames and arrows to the assembly image */
    void addToAssembly(CsiItem *csiItem, const QVector<PartMark> &marks, const QColor &color, qreal thickness);

    /* add the actions for the part at this position to the context menu of the assembly */
    void addToMenu(QMenu &menu, CsiItem *csiItem, const QPointF &position);

    /* returns true if the action was created by addToMenu, and performs it */
    bool trigger(QAction *action);

    /* switch the frame of the parts in these lines on, or off if all have it */
    void toggleFrame(const QVector<Where> &partLines);

    /* move the parts aside, change their transparency in their place, or put them back. Shows a dialog. */
    void moveAside(Step *step, const QVector<Where> &partLines);
}

#endif // PARTMARKS_H
