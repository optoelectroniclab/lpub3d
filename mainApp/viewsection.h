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
 *   0 !LPUB ASSEM VIEW_SECTION LOCAL <x> <y> <z> <height> <distance> <image width> <image height>
 *   0 !LPUB MULTI_STEP ASSEM ... , 0 !LPUB CALLOUT ASSEM ...
 *
 * x y z  - the point in the middle of the image, LDraw units from the middle of the assembly
 * height - visible height at this point, LDraw units
 * distance - from the camera to this point, LDraw units
 * image  - size of the image with the model scale 1, inches
 *
 * The image is rendered with the camera of the 3D view, so it is the same as there.
 * Native renderer only.
 *
 ***************************************************************************/

#ifndef VIEWSECTION_H
#define VIEWSECTION_H

#include <QSize>
#include <QString>
#include <QStringList>

class lcCamera;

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

    bool isValid() const { return mHeight > 0.0 && mDistance > 0.0 && mImageWidth > 0.0 && mImageHeight > 0.0; }
    bool isSame(const ViewSection &other) const;

    QStringList values() const;

    /* a short text for the name of the image file */
    QString key() const;

    /* size of the image in pixels */
    QSize imageSize(float modelScale, float dotsPerInch) const;

    /* move the camera and set its field of view, it keeps its direction */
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
};

#endif // VIEWSECTION_H
