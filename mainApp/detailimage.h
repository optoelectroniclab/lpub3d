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
 * Detailed images of assemblies, parts and submodel previews for the export.
 *
 * The layout of a page always uses the images in the resolution of the
 * document. With a pixel ratio above 1.0, an export also renders every image
 * with more pixels and draws it in the place of the normal one, so the page
 * looks the same but its models are sharper. Only for the native renderer.
 *
 * The detailed images are kept in the folder "detail" next to the normal
 * images and are used as long as they are not older.
 *
 ***************************************************************************/

#ifndef DETAILIMAGE_H
#define DETAILIMAGE_H

#include <QString>

class QGraphicsPixmapItem;
class QImage;
class QPainter;
class QPixmap;

namespace DetailImage
{

/* size of the detailed images relative to the normal ones for the next export */
void setFactor(qreal factor);

/* 1.0 if no detailed images are needed at the moment */
qreal factor();

/* detailed images are needed, but there is none for this image */
bool isMissing(const QString &imageFile);

QString fileName(const QString &imageFile);
/* the text is the position of the model in the image, see PartMarks::Projection */
bool save(const QImage &image, const QString &imageFile, const QString &text);

/* load a normal image, its detailed image is found again by paint() */
bool load(QPixmap *pixmap, const QString &imageFile);

/* draw the detailed image of the pixmap, false if there is none */
bool paint(QPainter *painter, const QGraphicsPixmapItem *item);

/* no detailed images while this object exists, e.g. for masks */
class Pause
{
public:
    Pause();
    ~Pause();
};

} // namespace DetailImage

#endif // DETAILIMAGE_H
