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
 * Section of an assembly image: only the part of the assembly that was visible
 * in the 3D view on the page is shown. Can be set for every step:
 *
 *   0 !LPUB ASSEM VIEW_SECTION LOCAL <x> <y> <z> <height> <distance> <image width> <image height> [<right> <down>]
 *   0 !LPUB MULTI_STEP ASSEM ... , 0 !LPUB CALLOUT ASSEM ...
 *
 * x y z  - the point in the middle of the image, LDraw units from the middle of the assembly
 * height - visible height at this point, LDraw units
 * distance - from the camera to this point, LDraw units
 * image  - size of the image with the model scale 1, inches
 * right down - the middle of the image from the point, inches with the model scale 1. So an edge of the image
 *          can be moved without a change of the perspective. Not there if the point is in the middle.
 *
 * The image is rendered with the camera of the 3D view, so it is the same as there.
 * Native renderer only.
 *
 ***************************************************************************/

#ifndef VIEWSECTION_H
#define VIEWSECTION_H

#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

class lcCamera;
namespace PartMarks { class Projection; }

class ViewSection
{
public:
    ViewSection() = default;
    explicit ViewSection(const QStringList &values);

    /*
     * What the camera shows in a view, for an image of the given size. If the shape of the image is different,
     * the image shows more than the view, but never less. The assembly is around the origin.
     */
    static ViewSection ofCamera(const lcCamera *camera, const QSizeF &viewSize, const QSizeF &imageSize,
                                float modelScale, float dotsPerInch);

    /*
     * Another frame for an existing image: the same view with the same scale, but only this area of it. The area is
     * in pixels of the image and can be larger than the image. The section is the one of the image, if it has one.
     */
    static ViewSection ofArea(const PartMarks::Projection &projection, const ViewSection &section, const QRectF &area,
                              float modelScale, float dotsPerInch);

    bool isValid() const { return mHeight > 0.0 && mDistance > 0.0 && mImageWidth > 0.0 && mImageHeight > 0.0; }
    bool isSame(const ViewSection &other) const;

    QStringList values() const;

    /* a short text for the name of the image file */
    QString key() const;

    /* size of the image in pixels */
    QSize imageSize(float modelScale, float dotsPerInch) const;

    /* size of the view with the point in the middle that contains the image, and the area of the image in it */
    QSize viewSize(float modelScale, float dotsPerInch) const;
    QRect imageArea(float modelScale, float dotsPerInch) const;

    /* move the camera and set its field of view for the view with the image, it keeps its direction */
    void applyTo(lcCamera *camera) const;

    /* the same for a view with another shape: the complete section is visible */
    void applyTo(lcCamera *camera, const QSizeF &viewSize) const;

    /* the camera of the 3D view without zoom */
    static float defaultFieldOfView();

    /* true if the complete image of the other section is visible here, with a small tolerance. For the same direction. */
    bool contains(const ViewSection &other, const lcCamera *camera) const;

private:
    double mPoint[3]    = { 0.0, 0.0, 0.0 };
    double mHeight      = 0.0;
    double mDistance    = 0.0;
    double mImageWidth  = 0.0;
    double mImageHeight = 0.0;
    double mRight       = 0.0;
    double mDown        = 0.0;
};

#endif // VIEWSECTION_H
