/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/


#include "viewsection.h"

#include <cmath>

#include <QCryptographicHash>

#include "lc_global.h"
#include "lc_math.h"
#include "camera.h"
#include "partmarks.h"

ViewSection::ViewSection(const QStringList &values)
{
    if (values.size() < 7)
        return;
    double numbers[9] = {};
    for (int i = 0; i < (values.size() < 9 ? 7 : 9); i++) {
        bool ok = false;
        numbers[i] = values[i].toDouble(&ok);
        if (!ok || !std::isfinite(numbers[i]))
            return;
    }
    std::copy(numbers, numbers + 3, mPoint);
    mHeight      = numbers[3];
    mDistance    = numbers[4];
    mImageWidth  = numbers[5];
    mImageHeight = numbers[6];
    mRight       = numbers[7];
    mDown        = numbers[8];
}

ViewSection ViewSection::ofCamera(const lcCamera *camera, const QSizeF &viewSize, const QSizeF &imageSize,
                                  float modelScale, float dotsPerInch)
{
    ViewSection section;
    if (!camera || viewSize.isEmpty() || imageSize.isEmpty() || !(modelScale > 0.0f) || !(dotsPerInch > 0.0f))
        return section;

    // the target is not always there, so look at the level of the middle of the assembly
    const lcVector3 position = camera->mPosition;
    lcVector3 front = lcVector3(camera->mTargetPosition) - position;
    const float targetDistance = front.Length();
    if (!(targetDistance > 0.0f))
        return section;
    front /= targetDistance;
    const float distance = qMax(lcDot(lcVector3(0.0f, 0.0f, 0.0f) - position, front), camera->m_zNear * 1.5f);
    const lcVector3 point = lcVector3LeoCADToLDraw(position + front * distance);
    for (int i = 0; i < 3; i++)
        section.mPoint[i] = double(point[i]);
    section.mDistance = double(distance);
    section.mHeight   = camera->IsOrtho() ? double(camera->GetOrthoHeight())
                                          : 2.0 * double(distance) * std::tan(double(camera->m_fovy) * M_PI / 360.0);
    section.mHeight *= qMax(1.0, (viewSize.width() / viewSize.height()) / (imageSize.width() / imageSize.height()));
    section.mImageWidth  = imageSize.width()  / double(modelScale * dotsPerInch);
    section.mImageHeight = imageSize.height() / double(modelScale * dotsPerInch);
    return section;
}

ViewSection ViewSection::ofArea(const PartMarks::Projection &projection, const ViewSection &section, const QRectF &area,
                                float modelScale, float dotsPerInch)
{
    ViewSection result;
    const double scale = double(modelScale * dotsPerInch);
    const QSizeF view = projection.viewSize();
    if (!projection.isValid() || area.isEmpty() || !(scale > 0.0))
        return result;

    const QPointF middle = QPointF(view.width(), view.height()) / 2.0;
    double unitsPerPixel;
    if (section.isValid()) {
        result = section;
        unitsPerPixel = section.mHeight / (section.mImageHeight * scale);
    } else {
        // the lines of sight in the middle and at the lower edge of the view, from the near to the far plane
        lcVector3 start, end, lowerStart, lowerEnd;
        projection.ray(middle - projection.topLeft(), start, end);
        projection.ray(middle + QPointF(0.0, view.height() / 2.0) - projection.topLeft(), lowerStart, lowerEnd);
        const double depth = double((end - start).Length());
        const double nearHeight = 2.0 * double((lowerStart - start).Length()), farHeight = 2.0 * double((lowerEnd - end).Length());
        if (!(depth > 0.0) || !(nearHeight > 0.0))
            return result;
        const lcVector3 front = (end - start) / float(depth);
        // look at the level of the middle of the assembly
        const double level = qMax(1.0, double(lcDot(lcVector3(0.0f, 0.0f, 0.0f) - start, front)));
        const bool ortho = farHeight - nearHeight < 0.01 * nearHeight;
        const double nearDistance = ortho ? double(lcCamera(false).m_zNear) : depth * nearHeight / (farHeight - nearHeight);
        const lcVector3 point = lcVector3LeoCADToLDraw(start + front * float(level));
        for (int i = 0; i < 3; i++)
            result.mPoint[i] = double(point[i]);
        result.mDistance = nearDistance + level;
        unitsPerPixel = (ortho ? nearHeight : nearHeight * result.mDistance / nearDistance) / view.height();
    }
    const QPointF center = projection.topLeft() + area.center() - middle;
    result.mHeight      = area.height() * unitsPerPixel;
    result.mImageWidth  = area.width()  / scale;
    result.mImageHeight = area.height() / scale;
    result.mRight       = center.x() / scale;
    result.mDown        = center.y() / scale;
    return result;
}

bool ViewSection::isSame(const ViewSection &other) const
{
    if (isValid() != other.isValid())
        return false;
    if (!isValid())
        return true;
    double distance = 0.0;
    for (int i = 0; i < 3; i++)
        distance = qMax(distance, std::abs(mPoint[i] - other.mPoint[i]));
    return distance < 0.01 * mHeight && std::abs(mHeight - other.mHeight) < 0.01 * mHeight &&
           std::abs(mDistance - other.mDistance) < 0.01 * mDistance &&
           std::abs(mRight - other.mRight) < 0.02 * mImageWidth && std::abs(mDown - other.mDown) < 0.02 * mImageHeight &&
           std::abs(mImageWidth  - other.mImageWidth)  < 0.02 * mImageWidth &&
           std::abs(mImageHeight - other.mImageHeight) < 0.02 * mImageHeight;
}

QStringList ViewSection::values() const
{
    const auto text = [] (double value, int decimals) { return QString::number(value, 'f', decimals); };
    QStringList result = { text(mPoint[0], 2), text(mPoint[1], 2), text(mPoint[2], 2), text(mHeight, 2), text(mDistance, 1), text(mImageWidth, 4), text(mImageHeight, 4) };
    if (std::abs(mRight) >= 0.0001 || std::abs(mDown) >= 0.0001)
        result << text(mRight, 4) << text(mDown, 4);
    return result;
}

QString ViewSection::key() const
{
    return QString::fromLatin1(QCryptographicHash::hash(values().join(' ').toLatin1(), QCryptographicHash::Md5).toHex().left(8));
}

QSize ViewSection::imageSize(float modelScale, float dotsPerInch) const
{
    const double scale = double(modelScale * dotsPerInch);
    return QSize(qBound(1, qRound(mImageWidth * scale), 8192), qBound(1, qRound(mImageHeight * scale), 8192));
}

QSize ViewSection::viewSize(float modelScale, float dotsPerInch) const
{
    const double scale = double(modelScale * dotsPerInch);
    return imageSize(modelScale, dotsPerInch) + QSize(qAbs(qRound(2.0 * mRight * scale)), qAbs(qRound(2.0 * mDown * scale)));
}

QRect ViewSection::imageArea(float modelScale, float dotsPerInch) const
{
    // the additional part of the view is at the side opposite to the image
    const double scale = double(modelScale * dotsPerInch);
    return QRect(QPoint(qMax(0, qRound(2.0 * mRight * scale)), qMax(0, qRound(2.0 * mDown * scale))), imageSize(modelScale, dotsPerInch));
}

void ViewSection::applyTo(lcCamera *camera, const QSizeF &viewSize) const
{
    // the middle of the image in the middle of the view
    ViewSection section = *this;
    section.mRight = section.mDown = 0.0;
    section.applyTo(camera);
    const lcMatrix44 &worldView = camera->mWorldView;
    const double units = mHeight / mImageHeight;
    const lcVector3 right(worldView.r[0].x, worldView.r[1].x, worldView.r[2].x), up(worldView.r[0].y, worldView.r[1].y, worldView.r[2].y);
    const lcVector3 move = lcVector3LeoCADToLDraw(right * float(mRight * units) - up * float(mDown * units));
    for (int i = 0; i < 3; i++)
        section.mPoint[i] += double(move[i]);
    section.mHeight *= qMax(1.0, (mImageWidth / mImageHeight) / (viewSize.width() / viewSize.height()));
    section.applyTo(camera);
}

float ViewSection::defaultFieldOfView()
{
    return lcCamera(false).m_fovy;
}

bool ViewSection::contains(const ViewSection &other, const lcCamera *camera) const
{
    // the directions to the right and up in the view
    const lcMatrix44 &worldView = camera->mWorldView;
    const lcVector3 distance = lcVector3LDrawToLeoCAD(lcVector3(float(other.mPoint[0] - mPoint[0]), float(other.mPoint[1] - mPoint[1]),
                                                                float(other.mPoint[2] - mPoint[2])));
    const lcVector3 inView = lcMul30(distance, worldView);
    const double width = mHeight * mImageWidth / mImageHeight, otherWidth = other.mHeight * other.mImageWidth / other.mImageHeight;
    const double tolerance = 0.03;
    return std::abs(double(inView.x)) + otherWidth    / 2.0 <= width   / 2.0 + tolerance * otherWidth &&
           std::abs(double(inView.y)) + other.mHeight / 2.0 <= mHeight / 2.0 + tolerance * other.mHeight;
}

void ViewSection::applyTo(lcCamera *camera) const
{
    // the 3D view uses the default values
    const lcCamera view(false);
    camera->m_zNear = view.m_zNear;
    camera->m_zFar  = view.m_zFar;

    const double height = mHeight * (1.0 + 2.0 * std::abs(mDown) / mImageHeight);    // of the view, see viewSize
    const double angle = camera->IsOrtho() ? height / mDistance : 2.0 * std::atan(height / (2.0 * mDistance));
    camera->m_fovy = float(angle * 180.0 / M_PI);
    const lcVector3 back  = lcNormalize(lcVector3(camera->mPosition) - lcVector3(camera->mTargetPosition));
    const lcVector3 point = lcVector3LDrawToLeoCAD(lcVector3(float(mPoint[0]), float(mPoint[1]), float(mPoint[2])));
    camera->SetPosition(point + back * float(mDistance), 1, false);
    camera->SetTargetPosition(point, 1, false);
    camera->UpdatePosition(1);
}
