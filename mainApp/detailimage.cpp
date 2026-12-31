/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/


#include "detailimage.h"
#include "lpub.h"
#include "lpub_preferences.h"
#include "partmarks.h"

#include <QDir>
#include <QFileInfo>
#include <QGraphicsPixmapItem>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QPixmap>

namespace {

const QString FactorKey = QStringLiteral("DetailFactor");

qreal exportFactor = 1.0;
int   paused       = 0;
QHash<qint64, QString> imageFiles;      // image file of a pixmap, by its cache key

} // namespace

void DetailImage::setFactor(qreal factor)
{
    exportFactor = factor;
    imageFiles.clear();
}

qreal DetailImage::factor()
{
    return exportFactor > 1.0 && !paused && Gui::exporting() && !Gui::exportingObjects() &&
           Preferences::preferredRenderer == RENDERER_NATIVE ? exportFactor : 1.0;
}

QString DetailImage::fileName(const QString &imageFile)
{
    const QFileInfo info(imageFile);
    return info.absolutePath() + "/detail/" + info.fileName();
}

bool DetailImage::isMissing(const QString &imageFile)
{
    if (factor() <= 1.0)
        return false;
    const QFileInfo detail(fileName(imageFile));
    if (!detail.exists() || detail.lastModified() < QFileInfo(imageFile).lastModified())
        return true;
    return !qFuzzyCompare(QImageReader(detail.filePath()).text(FactorKey).toDouble(), exportFactor);
}

bool DetailImage::save(const QImage &image, const QString &imageFile, const QString &text)
{
    const QString file = fileName(imageFile);
    QDir().mkpath(QFileInfo(file).absolutePath());
    QImageWriter writer(file, "PNG");
    writer.setQuality(80);              // larger, but much faster
    writer.setText(FactorKey, QString::number(exportFactor, 'g', 10));
    if (!text.isEmpty())
        writer.setText(PartMarks::TextKey, text);
    return writer.write(image);
}

bool DetailImage::load(QPixmap *pixmap, const QString &imageFile)
{
    const bool loaded = pixmap->load(imageFile);
    if (loaded && factor() > 1.0)
        imageFiles.insert(pixmap->cacheKey(), imageFile);
    return loaded;
}

bool DetailImage::paint(QPainter *painter, const QGraphicsPixmapItem *item)
{
    if (factor() <= 1.0)
        return false;
    const QString imageFile = imageFiles.value(item->pixmap().cacheKey());
    if (imageFile.isEmpty() || isMissing(imageFile))
        return false;
    const QImage detail(fileName(imageFile));
    if (detail.isNull())
        return false;
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->drawImage(QRectF(item->offset(), QSizeF(item->pixmap().size())), detail);
    painter->restore();
    return true;
}

DetailImage::Pause::Pause()  { paused++; }
DetailImage::Pause::~Pause() { paused--; }
