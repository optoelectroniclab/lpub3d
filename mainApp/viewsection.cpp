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

ViewSection::ViewSection(const QStringList &values)
{
    if (values.size() < 7)
        return;
    double numbers[7];
    for (int i = 0; i < 7; i++) {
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
           std::abs(mImageWidth  - other.mImageWidth)  < 0.02 * mImageWidth &&
           std::abs(mImageHeight - other.mImageHeight) < 0.02 * mImageHeight;
}

QStringList ViewSection::values() const
{
    const auto text = [] (double value, int decimals) { return QString::number(value, 'f', decimals); };
    return { text(mPoint[0], 2), text(mPoint[1], 2), text(mPoint[2], 2), text(mHeight, 2), text(mDistance, 1), text(mImageWidth, 4), text(mImageHeight, 4) };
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

void ViewSection::applyTo(lcCamera *camera, const QSizeF &viewSize) const
{
    ViewSection section = *this;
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

    const double angle = camera->IsOrtho() ? mHeight / mDistance : 2.0 * std::atan(mHeight / (2.0 * mDistance));
    camera->m_fovy = float(angle * 180.0 / M_PI);
    const lcVector3 back  = lcNormalize(lcVector3(camera->mPosition) - lcVector3(camera->mTargetPosition));
    const lcVector3 point = lcVector3LDrawToLeoCAD(lcVector3(float(mPoint[0]), float(mPoint[1]), float(mPoint[2])));
    camera->SetPosition(point + back * float(mDistance), 1, false);
    camera->SetTargetPosition(point, 1, false);
    camera->UpdatePosition(1);
}
