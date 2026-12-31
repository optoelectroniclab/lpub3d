/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/


#include "partmarks.h"

#include <QAction>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGraphicsItem>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneMouseEvent>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QBitmap>
#include <QRegularExpression>
#include <QSlider>
#include <QSpinBox>
#include <algorithm>
#include <cfloat>
#include <cmath>

#include "lc_global.h"
#include "lc_math.h"
#include "lc_application.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "object.h"
#include "piece.h"
#include "pieceinf.h"
#include "project.h"

#include "lpub.h"
#include "step.h"
#include "csiitem.h"
#include "imageoutline.h"
#include "submodelpages.h"

namespace
{

const char FrameMeta[]  = "PART_FRAME";
const char OffsetMeta[] = "PART_OFFSET";
const char TransparencyWord[] = "TRANSPARENCY";

/* proposed in the dialog, then the last value */
int proposedTransparency = 60;

/* two bricks up, the y axis points down */
const double DefaultOffset[3] = { 0.0, -48.0, 0.0 };

/* an axis that is less visible than this points to the viewer */
const double VisibleAxis = 0.3;

/* offsets are multiples of half a plate */
const double Grid = 4.0;

QString number(double value)
{
    return QString::number(qRound64(value * 1000.0) / 1000.0);
}

qreal length(const QPointF &point)
{
    return std::hypot(point.x(), point.y());
}

/* Arrow with a light border. The coordinates are those of the assembly image. */
class ArrowItem : public QGraphicsItem
{
public:
    ArrowItem(const QColor &color, qreal thickness, QGraphicsItem *parent)
        : QGraphicsItem(parent), mColor(color), mThickness(std::max<qreal>(1.5, thickness))
    {
        setAcceptedMouseButtons(Qt::NoButton);
    }

    void setLine(const QPointF &from, const QPointF &to)
    {
        prepareGeometryChange();
        mPath = QPainterPath();
        const qreal distance = length(to - from);
        if (distance < 1.0)
            return;
        const QPointF along  = (to - from) / distance;
        const QPointF across(-along.y(), along.x());
        const qreal head = std::min(distance * 0.6, mThickness * 5.0);
        const QPointF neck = to - along * head;
        const qreal half = mThickness / 2.0, wide = head * 0.42;
        mPath.moveTo(from + across * half);
        mPath.lineTo(neck + across * half);
        mPath.lineTo(neck + across * wide);
        mPath.lineTo(to);
        mPath.lineTo(neck - across * wide);
        mPath.lineTo(neck - across * half);
        mPath.lineTo(from - across * half);
        mPath.closeSubpath();
    }

    QRectF boundingRect() const override
    {
        const qreal margin = mThickness + 1.0;
        return mPath.boundingRect().adjusted(-margin, -margin, margin, margin);
    }

    QPainterPath shape() const override { return QPainterPath(); }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        if (mPath.isEmpty())
            return;
        painter->setRenderHint(QPainter::Antialiasing);
        painter->strokePath(mPath, QPen(QColor(255, 255, 255, 220), mThickness * 0.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->fillPath(mPath, mColor);
    }

private:
    QColor       mColor;
    qreal        mThickness;
    QPainterPath mPath;
};

/* The area of a part that was moved aside. It is dragged along the axes of the model. */
class HandleItem : public QGraphicsItem
{
public:
    HandleItem(const PartMark &mark, const PartMarks::Projection &projection, const QImage &mask,
               const QPixmap &assembly, ArrowItem *arrow, CsiItem *parent)
        : QGraphicsItem(parent), mMark(mark), mProjection(projection), mMask(mask), mAssembly(assembly), mArrow(arrow)
    {
        // a coarse shape is sufficient for the mouse
        const int factor = 4;
        const QImage small = mask.scaled(mask.width() / factor + 1, mask.height() / factor + 1, Qt::IgnoreAspectRatio,
                                         Qt::SmoothTransformation);
        QImage bits(small.size(), QImage::Format_MonoLSB);
        bits.setColorTable({ qRgb(255, 255, 255), qRgb(0, 0, 0) });    // black is inside
        bits.fill(0);
        for (int y = 0; y < small.height(); y++)
            for (int x = 0; x < small.width(); x++)
                if (qGray(small.pixel(x, y)) > 60)
                    bits.setPixel(x, y, 1);
        QPainterPath path;
        path.addRegion(QRegion(QBitmap::fromImage(bits)));
        mShape = QTransform::fromScale(qreal(mask.width()) / small.width(), qreal(mask.height()) / small.height()).map(path);
        mArea = mShape.boundingRect();

        // behind the assembly: a marker to drag it out
        mHidden = mArea.width() < 3.0 || mArea.height() < 3.0;
        if (mHidden) {
            const qreal size = std::max(24.0, std::min(assembly.width(), assembly.height()) * 0.1);
            mArea = QRectF(-size / 2.0, -size / 2.0, size, size).translated(mProjection.map(mMark.position));
            mShape = QPainterPath();
            mShape.addRect(mArea);
        }

        // the arrow ends where the center of the part would be
        double nominal[3];
        moved(nominal, -mMark.offset[0], -mMark.offset[1], -mMark.offset[2]);
        mTip = mArea.center() + mProjection.map(nominal) - mProjection.map(mMark.position);
        updateArrow(QPointF());

        setAcceptedMouseButtons(Qt::LeftButton);
        setFlag(QGraphicsItem::ItemIsFocusable, true);
        setCursor(Qt::SizeAllCursor);
        setToolTip(mHidden ? QObject::tr("Part moved aside, but hidden by the assembly - drag to move it along an axis, Del puts it back")
                           : QObject::tr("Part moved aside - drag to move it along an axis, Del puts it back"));
    }

    QRectF boundingRect() const override { return mArea; }
    QPainterPath shape() const override { return mShape; }
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        if (!mHidden || Gui::exporting())
            return;
        QPen pen(Qt::red, 0, Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(QColor(255, 255, 255, 120));
        painter->drawRect(mArea);
    }

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override
    {
        event->accept();
        setFocus(Qt::MouseFocusReason);
        mSteps = 0;
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override
    {
        const QPointF distance = event->pos() - event->buttonDownPos(Qt::LeftButton);

        // the axis with the direction in the image that fits best
        mSteps = 0;
        QPointF shift;
        qreal best = 0.0;
        for (int axis = 0; axis < 3; axis++) {
            const QPointF step = image(axis, 1);
            const qreal size = length(step);
            if (size < 0.05 || mProjection.visibility(mMark.axes[axis]) < VisibleAxis)
                continue;
            const qreal along = QPointF::dotProduct(distance, step) / size;
            if (std::abs(along) > best) {
                best   = std::abs(along);
                mAxis  = axis;
                mSteps = qRound(along / size);
                shift  = image(axis, mSteps);
            }
        }

        if (!mGhost) {
            QImage part = mAssembly.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            QPainter painter(&part);
            painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QImage alpha = mMask.convertToFormat(QImage::Format_Grayscale8);
            alpha.reinterpretAsFormat(QImage::Format_Alpha8);
            painter.drawImage(0, 0, alpha);
            painter.end();
            mGhost = new QGraphicsPixmapItem(QPixmap::fromImage(part), parentItem());
            mGhost->setAcceptedMouseButtons(Qt::NoButton);
            mGhost->setOpacity(0.75);
        }
        mGhost->setPos(shift);
        updateArrow(shift);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *) override
    {
        if (!mSteps)
            return;
        PartMark mark = mMark;
        mark.offset[mAxis] += mSteps * Grid;
        mSteps = 0;
        PartMarks::write({ mark }, "MovePartAside");  // the page is redrawn, do not touch this item anymore
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override
    {
        event->ignore();        // rotate the assembly
    }

    void contextMenuEvent(QGraphicsSceneContextMenuEvent *event) override
    {
        event->ignore();        // menu of the assembly
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
        if (event->key() != Qt::Key_Delete || modifiers != Qt::NoModifier) {
            event->ignore();
            return;
        }
        event->accept();
        PartMark mark = mMark;
        std::fill(mark.offset, mark.offset + 3, 0.0);
        PartMarks::write({ mark }, "MovePartBack");   // the page is redrawn, do not touch this item anymore
    }

private:
    /* the position of the part, moved along the axes of the model */
    void moved(double result[3], double x, double y, double z) const
    {
        for (int i = 0; i < 3; i++)
            result[i] = mMark.position[i] + x * mMark.axes[0][i] + y * mMark.axes[1][i] + z * mMark.axes[2][i];
    }

    /* movement in the image for steps of the grid along an axis */
    QPointF image(int axis, int steps) const
    {
        double to[3], by[3] = { 0.0, 0.0, 0.0 };
        by[axis] = steps * Grid;
        moved(to, by[0], by[1], by[2]);
        return mProjection.map(to) - mProjection.map(mMark.position);
    }

    /* from the edge of the part to its place */
    void updateArrow(const QPointF &shift)
    {
        const QPointF center = mArea.center() + shift;
        const QPointF way = mTip - center;
        QPointF start = center;
        for (int i = 100; i > 0; i--) {
            const QPointF point = center + way * i / 100.0;
            if (mShape.contains(point - shift)) {
                start = point;
                break;
            }
        }
        // the part covers its place in the image, or nearly
        if (length(mTip - start) < 12.0)
            start = center;
        mArrow->setLine(start, mTip);
    }

    PartMark              mMark;
    PartMarks::Projection mProjection;
    QImage                mMask;
    QPixmap               mAssembly;
    ArrowItem            *mArrow;
    QGraphicsPixmapItem  *mGhost = nullptr;
    QPainterPath          mShape;
    QRectF                mArea;
    QPointF               mTip;
    bool                  mHidden = false;
    int                   mAxis  = 0;
    int                   mSteps = 0;
};

/* image without mouse functions */
class FrameItem : public QGraphicsPixmapItem
{
public:
    FrameItem(const QPixmap &pixmap, QGraphicsItem *parent) : QGraphicsPixmapItem(pixmap, parent)
    {
        setAcceptedMouseButtons(Qt::NoButton);
    }
    QPainterPath shape() const override { return QPainterPath(); }
};

QAction *frameAction  = nullptr;
QAction *offsetAction = nullptr;
Where    menuPart;
Step    *menuStep     = nullptr;

/* the part of the 3D viewer at this position of the image */
const lcPiece *pieceAt(const PartMarks::Projection &projection, const QPointF &position)
{
    const lcModel *model = gMainWindow ? gMainWindow->GetActiveModel() : nullptr;
    if (!model || !projection.isValid())
        return nullptr;
    lcObjectRayTest test;
    test.ViewCamera     = nullptr;
    test.PiecesOnly     = true;
    test.IgnoreSelected = false;
    projection.ray(position, test.Start, test.End);
    model->RayTest(test);
    return static_cast<const lcPiece *>(test.ObjectSection.Object);
}

/* a submodel is the only part so far: the 3D viewer has its parts instead, all of them stand for the submodel */
bool isOnlySubmodel(const Step *step)
{
    return Render::isSingleSubfile(lpub->ldrawFile.getViewerStepUnrotatedContents(step->viewerStepKey));
}

} // namespace

int PartMarks::partLine(Step *step, const lcPiece *piece)
{
    if (isOnlySubmodel(step))
        return step->getLineTypeRelativeIndex(0);

    const int index = piece->GetLineTypeIndex();
    const int line = index < 0 ? -1 : step->getLineTypeRelativeIndex(index);
    if (line < 0)
        return -1;
    static const QRegularExpression folder("[\\\\/]");
    const QString fileName = SubmodelPages::tokens(gui->readLine(Where(step->topOfStep().modelName, line))).value(14).section(folder, -1);
    const QString pieceName = QString::fromLatin1(piece->mPieceInfo->mFileName).section(folder, -1);
    // a part with another colour can have a suffix
    return fileName.isEmpty() || !pieceName.startsWith(fileName.section('.', 0, -2), Qt::CaseInsensitive) ? -1 : line;
}

namespace
{
using PartMarks::partLine;

/* the part that was moved aside, if it is also visible in its place at this position of the image */
const lcPiece *pieceInPlaceAt(Step *step, const QSize &size, const QPointF &position)
{
    const lcModel *model = gMainWindow ? gMainWindow->GetActiveModel() : nullptr;
    if (!model)
        return nullptr;
    for (const PartMark &mark : step->partMarks) {
        const QPoint pixel = position.toPoint();
        if (!mark.showsPlace() || mark.placeMask.size() != size || !mark.placeMask.valid(pixel) || qGray(mark.placeMask.pixel(pixel)) < 128)
            continue;
        for (const auto &piece : model->GetPieces())
            if (partLine(step, piece.get()) == mark.where.lineNumber)
                return piece.get();
    }
    return nullptr;
}

/*
 * Where parts are moved first: up, or if this is not visible in the image (top or bottom view)
 * the shortest way along an axis of the model out of the assembly. The same for all parts.
 */
void firstOffset(Step *step, const QVector<Where> &partLines, double offset[3])
{
    std::copy(DefaultOffset, DefaultOffset + 3, offset);
    const lcModel *model = gMainWindow ? gMainWindow->GetActiveModel() : nullptr;
    const PartMarks::Projection projection = step ? PartMarks::Projection::read(step->pngName) : PartMarks::Projection();
    if (!model || !projection.isValid())
        return;

    // center and area of the parts in the image, and the area of the assembly without parts that were moved aside
    struct Place { double center[3]; QRectF area; };
    QVector<Place> places;
    QRectF assembly;
    for (const auto &piece : model->GetPieces()) {
        const int line = partLine(step, piece.get());
        const bool moving = std::any_of(partLines.begin(), partLines.end(), [line] (const Where &where) { return where.lineNumber == line; });
        if (!moving && line >= 0 && PartMarks::read(Where(step->topOfStep().modelName, line)).hasOffset())
            continue;
        lcVector3 low(FLT_MAX, FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX, -FLT_MAX);
        piece->CompareBoundingBox(low, high);
        Place place;
        QPolygonF corners;
        for (int i = 0; i < 9; i++) {
            const lcVector3 corner = i == 8 ? (low + high) * 0.5f
                                            : lcVector3(i & 1 ? low.x : high.x, i & 2 ? low.y : high.y, i & 4 ? low.z : high.z);
            const lcVector3 ldraw = lcVector3LeoCADToLDraw(corner);
            for (int k = 0; k < 3; k++)
                place.center[k] = double(ldraw[k]);
            corners << projection.map(place.center);
        }
        place.area = corners.boundingRect();
        assembly |= place.area;
        if (moving)
            places << place;
    }
    if (places.isEmpty())
        return;

    double axes[3][3];
    step->modelAxes(axes);
    const auto shift = [&] (const Place &place, int axis, double distance) {
        double to[3];
        for (int i = 0; i < 3; i++)
            to[i] = place.center[i] + axes[axis][i] * distance;
        return projection.map(to) - projection.map(place.center);
    };
    if (projection.visibility(axes[1]) >= VisibleAxis)
        return;

    const double maximum = 4000.0, distanceStep = 2.0 * Grid;
    double shortest = maximum;
    for (int axis = 0; axis < 3; axis++) {
        if (projection.visibility(axes[axis]) < VisibleAxis)
            continue;
        for (double direction : { 1.0, -1.0 }) {
            const auto inside = [&] (double distance) {
                return std::any_of(places.begin(), places.end(), [&] (const Place &place) {
                    return place.area.translated(shift(place, axis, direction * distance)).intersects(assembly);
                });
            };
            double distance = distanceStep;
            while (distance < shortest && inside(distance))
                distance += distanceStep;
            distance += 2.0 * distanceStep;     // a gap
            if (distance < shortest) {
                shortest = distance;
                std::fill(offset, offset + 3, 0.0);
                offset[axis] = direction * distance;
            }
        }
    }
}

} // namespace

/****************************************************************************
 * Projection
 ***************************************************************************/

QString PartMarks::Projection::text(const lcMatrix44 &worldViewProjection, int width, int height, const QPoint &topLeft)
{
    QStringList values;
    for (int row = 0; row < 4; row++)
        for (int column = 0; column < 4; column++)
            values << QString::number(double(worldViewProjection.r[row][column]), 'g', 9);
    values << QString::number(width) << QString::number(height) << QString::number(topLeft.x()) << QString::number(topLeft.y());
    return values.join(' ');
}

PartMarks::Projection PartMarks::Projection::read(const QString &imageFile)
{
    return fromText(QImageReader(imageFile).text(TextKey));
}

PartMarks::Projection PartMarks::Projection::fromText(const QString &text)
{
    Projection result;
    const QStringList values = text.split(' ', Qt::SkipEmptyParts);
    if (values.size() != 20)
        return result;
    for (int i = 0; i < 16; i++)
        result.mMatrix[i] = values[i].toFloat();
    result.mSize    = QSizeF(values[16].toDouble(), values[17].toDouble());
    result.mTopLeft = QPointF(values[18].toDouble(), values[19].toDouble());
    result.mValid   = !result.mSize.isEmpty();
    return result;
}

QPointF PartMarks::Projection::map(const double point[3]) const
{
    const lcVector3 p = lcVector3LDrawToLeoCAD(lcVector3(float(point[0]), float(point[1]), float(point[2])));
    double h[4];
    for (int i = 0; i < 4; i++)
        h[i] = double(p[0]) * mMatrix[i] + double(p[1]) * mMatrix[4 + i] + double(p[2]) * mMatrix[8 + i] + mMatrix[12 + i];
    if (std::abs(h[3]) < 1e-9)
        return QPointF();
    return QPointF((h[0] / h[3] + 1.0) / 2.0 * mSize.width(), (1.0 - h[1] / h[3]) / 2.0 * mSize.height()) - mTopLeft;
}

void PartMarks::Projection::ray(const QPointF &pixel, lcVector3 &start, lcVector3 &end) const
{
    lcMatrix44 matrix;
    for (int i = 0; i < 16; i++)
        matrix.r[i / 4][i % 4] = mMatrix[i];
    const lcMatrix44 inverse = lcMatrix44Inverse(matrix);
    const QPointF position = pixel + mTopLeft;
    const float x = float(position.x() / mSize.width() * 2.0 - 1.0);
    const float y = float(1.0 - position.y() / mSize.height() * 2.0);
    const auto point = [&] (float depth) {
        const lcVector4 p = lcMul4(lcVector4(x, y, depth, 1.0f), inverse);
        return lcVector3(p[0] / p[3], p[1] / p[3], p[2] / p[3]);
    };
    start = point(-1.0f);
    end   = point(1.0f);
}

double PartMarks::Projection::visibility(const double direction[3]) const
{
    // in the middle of the view, so that it does not depend on the perspective
    lcVector3 start, end;
    ray(QPointF(mSize.width() / 2.0, mSize.height() / 2.0) - mTopLeft, start, end);
    const lcVector3 sight = lcNormalize(end - start);
    const lcVector3 axis  = lcNormalize(lcVector3LDrawToLeoCAD(lcVector3(float(direction[0]), float(direction[1]), float(direction[2]))));
    const double along = std::min(1.0, std::abs(double(lcDot(sight, axis))));
    return std::sqrt(1.0 - along * along);
}

QString PartMarks::Projection::shifted(const QPoint &origin) const
{
    lcMatrix44 matrix;
    for (int i = 0; i < 16; i++)
        matrix.r[i / 4][i % 4] = mMatrix[i];
    return text(matrix, int(mSize.width()), int(mSize.height()), mTopLeft.toPoint() + origin);
}

QPoint PartMarks::Projection::origin(const Projection &other) const
{
    // a larger image has the same center and scale
    const QPointF distance = (other.mTopLeft - QPointF(other.mSize.width(), other.mSize.height()) / 2.0)
                           - (mTopLeft - QPointF(mSize.width(), mSize.height()) / 2.0);
    return distance.toPoint();
}

/****************************************************************************
 * Settings in the model file
 ***************************************************************************/

bool PartMarks::isMarkLine(const QString &line)
{
    if (!line.contains(QLatin1String("PART_")))
        return false;
    const QStringList words = line.split(' ', Qt::SkipEmptyParts);
    return words.value(0) == QLatin1String("0") &&
            (words.value(1) == QLatin1String("!LPUB") || words.value(1) == QLatin1String("LPUB")) &&
            (words.value(2) == QLatin1String(FrameMeta) || words.value(2) == QLatin1String(OffsetMeta));
}

PartMark PartMarks::read(const Where &partLine)
{
    PartMark mark;
    mark.where = partLine;
    for (int i = partLine.lineNumber - 1; i >= 0; i--) {
        const QString line = lpub->ldrawFile.readLine(partLine.modelName, i);
        if (!isMarkLine(line))
            break;
        const QStringList words = line.split(' ', Qt::SkipEmptyParts);
        if (words[2] == QLatin1String(FrameMeta))
            mark.frame = words.value(3) == QLatin1String("TRUE");
        else
            for (int axis = 0; axis < 3; axis++) {
                const double value = words.value(3 + axis).toDouble();
                mark.offset[axis] = std::isfinite(value) ? value : 0.0;
            }
        if (words[2] == QLatin1String(OffsetMeta)) {
            bool ok = words.value(6) == QLatin1String(TransparencyWord);
            const double value = ok ? words.value(7).toDouble(&ok) : 100.0;
            mark.transparency = ok && std::isfinite(value) ? std::clamp(value, 0.0, 100.0) : 100.0;
        }
    }
    return mark;
}

void PartMarks::write(QVector<PartMark> marks, const QString &undoName)
{
    // from bottom to top, then the lines above keep their numbers
    std::sort(marks.begin(), marks.end(), [] (const PartMark &a, const PartMark &b) { return a.where.lineNumber > b.where.lineNumber; });
    gui->beginMacro(undoName);
    for (const PartMark &mark : marks) {
        int line = mark.where.lineNumber;
        while (line > 0 && isMarkLine(lpub->ldrawFile.readLine(mark.where.modelName, line - 1)))
            gui->deleteLine(Where(mark.where.modelName, --line));
        const Where here(mark.where.modelName, line);
        if (mark.hasOffset()) {
            QString line = QString("0 !LPUB %1 %2 %3 %4").arg(QLatin1String(OffsetMeta), number(mark.offset[0]),
                                                              number(mark.offset[1]), number(mark.offset[2]));
            line += QString(" %1 %2").arg(QLatin1String(TransparencyWord), number(mark.transparency));
            gui->insertLine(here, line);
        }
        if (mark.frame)
            gui->insertLine(here, QString("0 !LPUB %1 TRUE").arg(QLatin1String(FrameMeta)));
    }
    gui->endMacro();
}

QStringList PartMarks::shiftedParts(const QStringList &parts, QVector<PartMark> &marks)
{
    QStringList result = parts;
    for (PartMark &mark : marks) {
        mark.shiftedLine = mark.line;
        if (!mark.hasOffset())
            continue;
        const int index = int(result.lastIndexOf(mark.line));   // the parts of this step are at the end
        QStringList tokens = SubmodelPages::tokens(mark.line);
        if (index < 0 || tokens.size() < 15)
            continue;
        for (int axis = 0; axis < 3; axis++)
            tokens[2 + axis] = number(tokens[2 + axis].toDouble() + mark.offset[axis]);
        mark.shiftedLine = tokens.join(' ');
        result[index] = mark.shiftedLine;
    }
    return result;
}

QStringList PartMarks::partsInPlace(const QStringList &parts, const QVector<PartMark> &marks, double transparency, QStringList &placeLines)
{
    QStringList result = parts;
    placeLines.clear();
    for (const PartMark &mark : marks) {
        if (!mark.needsPlace() || mark.transparency != transparency)
            continue;
        const QStringList shifted = SubmodelPages::tokens(mark.shiftedLine), nominal = SubmodelPages::tokens(mark.line);
        if (shifted.size() < 15 || nominal.size() < 15)
            continue;
        // the colour and the name can be different in the image, if parts are faded or highlighted
        for (int i = int(result.size()) - 1; i >= 0; i--) {
            QStringList tokens = SubmodelPages::tokens(result[i]);
            if (tokens.size() < 15 || tokens[0] != QLatin1String("1") || tokens.mid(2, 12) != shifted.mid(2, 12))
                continue;
            for (int axis = 2; axis < 5; axis++)
                tokens[axis] = nominal[axis];
            const QString line = tokens.join(' ');
            result.insert(i + 1, line);
            placeLines << line;
            break;
        }
    }
    return result;
}

bool PartMarks::blend(const QString &imageFile, const QString &originalFile, const QString &placeFile, double transparency)
{
    const Projection projection = Projection::read(imageFile), placeProjection = Projection::read(placeFile),
                     originalProjection = Projection::read(originalFile);
    const QImage image(imageFile), place(placeFile), original(originalFile);
    if (image.isNull() || place.isNull() || original.isNull() ||
        !projection.isValid() || !placeProjection.isValid() || !originalProjection.isValid())
        return false;

    const QRect placeArea(projection.origin(placeProjection), place.size());
    const QRect area = image.rect().united(placeArea);
    const auto enlarged = [&area] (const QImage &source, const QPoint &position) {
        QImage result(area.size(), QImage::Format_ARGB32_Premultiplied);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage(position - area.topLeft(), source.convertToFormat(QImage::Format_ARGB32_Premultiplied));
        return result;
    };
    QImage result = enlarged(image, QPoint(0, 0));
    const QImage first  = enlarged(original, projection.origin(originalProjection));
    const QImage second = enlarged(place, placeArea.topLeft());

    // the images are the same except for the visible areas of the parts in their place
    const int opacity = qRound(255.0 * (1.0 - transparency / 100.0));
    for (int y = 0; y < result.height(); y++) {
        QRgb *to = reinterpret_cast<QRgb *>(result.scanLine(y));
        const QRgb *from = reinterpret_cast<const QRgb *>(second.constScanLine(y));
        const QRgb *before = reinterpret_cast<const QRgb *>(first.constScanLine(y));
        for (int x = 0; x < result.width(); x++) {
            if (before[x] == from[x])
                continue;
            const auto mix = [&] (int a, int b) { return (a * (255 - opacity) + b * opacity + 127) / 255; };
            to[x] = qRgba(mix(qRed(to[x]), qRed(from[x])), mix(qGreen(to[x]), qGreen(from[x])),
                          mix(qBlue(to[x]), qBlue(from[x])), mix(qAlpha(to[x]), qAlpha(from[x])));
        }
    }
    result = result.convertToFormat(QImage::Format_ARGB32);
    result.setDotsPerMeterX(image.dotsPerMeterX());
    result.setDotsPerMeterY(image.dotsPerMeterY());
    for (const QString &key : image.textKeys())
        result.setText(key, image.text(key));
    result.setText(TextKey, projection.shifted(area.topLeft()));
    return result.save(imageFile, "PNG");
}

void PartMarks::toggleFrame(const QVector<Where> &partLines)
{
    QVector<PartMark> marks;
    bool all = true;
    for (const Where &where : partLines) {
        marks << read(where);
        all = all && marks.last().frame;
    }
    for (PartMark &mark : marks)
        mark.frame = !all;
    if (!marks.isEmpty())
        write(marks, "PartFrame");
}

void PartMarks::moveAside(Step *step, const QVector<Where> &partLines)
{
    QVector<PartMark> marks;
    for (const Where &where : partLines)
        marks << read(where);
    if (marks.isEmpty())
        return;
    const auto first = std::find_if(marks.cbegin(), marks.cend(), [] (const PartMark &mark) { return mark.hasOffset(); });
    const bool anyOffset = first != marks.cend();

    QDialog dialog(gui);
    dialog.setObjectName("partAsideDialog");
    dialog.setWindowTitle(QObject::tr("Move Aside with an Arrow"));
    QSlider *slider = new QSlider(Qt::Horizontal, &dialog);
    slider->setObjectName("partTransparencySlider");
    slider->setRange(0, 100);
    slider->setPageStep(10);
    slider->setTickInterval(10);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setMinimumWidth(260);
    QSpinBox *box = new QSpinBox(&dialog);
    box->setObjectName("partTransparencyBox");
    box->setRange(0, 100);
    box->setSuffix(QObject::tr(" %"));
    QObject::connect(slider, &QSlider::valueChanged, box, &QSpinBox::setValue);
    QObject::connect(box, QOverload<int>::of(&QSpinBox::valueChanged), slider, &QSlider::setValue);
    slider->setValue(anyOffset ? qRound(first->transparency) : proposedTransparency);
    box->setToolTip(QObject::tr("The part in its place: opaque with 0 %, invisible with 100 %"));
    slider->setToolTip(box->toolTip());

    QHBoxLayout *row = new QHBoxLayout;
    row->addWidget(slider);
    row->addWidget(box);
    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const int PutBack = 2;
    if (anyOffset) {
        QPushButton *back = buttons->addButton(QObject::tr("Put Back"), QDialogButtonBox::ResetRole);
        back->setToolTip(QObject::tr("Show the part only in its place again"));
        QObject::connect(back, &QPushButton::clicked, &dialog, [&dialog] () { dialog.done(PutBack); });
    }
    QFormLayout *layout = new QFormLayout(&dialog);
    layout->addRow(QObject::tr("Transparency in its place:"), row);
    layout->addRow(buttons);
    const int result = dialog.exec();
    if (result == QDialog::Rejected)
        return;

    if (result == PutBack) {
        for (PartMark &mark : marks)
            std::fill(mark.offset, mark.offset + 3, 0.0);
        write(marks, "MovePartBack");
        return;
    }

    const int value = box->value();
    proposedTransparency = value;
    const bool allMoved = std::all_of(marks.cbegin(), marks.cend(), [] (const PartMark &mark) { return mark.hasOffset(); });
    if (allMoved && std::all_of(marks.cbegin(), marks.cend(), [value] (const PartMark &mark) { return qRound(mark.transparency) == value; }))
        return;
    double offset[3] = { 0.0, 0.0, 0.0 };
    if (!allMoved)
        firstOffset(step, partLines, offset);
    for (PartMark &mark : marks) {
        if (!mark.hasOffset())
            std::copy(offset, offset + 3, mark.offset);
        mark.transparency = value;
    }
    write(marks, allMoved ? "PartTransparency" : "MovePartAside");
}

/****************************************************************************
 * Assembly image
 ***************************************************************************/

void PartMarks::addToAssembly(CsiItem *csiItem, const QVector<PartMark> &marks, const QColor &color, qreal thickness)
{
    const QPixmap assembly = csiItem->pixmap();
    const Projection projection = Projection::read(csiItem->step->pngName);
    for (const PartMark &mark : marks) {
        if (mark.mask.isNull())
            continue;
        const QImage mask = mark.mask.size() == assembly.size() ? mark.mask : mark.mask.scaled(assembly.size());
        if (mark.frame) {
            // always where the part belongs
            QImage place = mark.placeMask.isNull() ? mask : mark.placeMask;
            if (place.size() != assembly.size())
                place = place.scaled(assembly.size());
            QPoint position;
            const QImage image = ImageOutline::outline(place, color, thickness, position);
            if (!image.isNull())
                (new FrameItem(QPixmap::fromImage(image), csiItem))->setPos(position);
        }
        if (mark.hasOffset() && projection.isValid()) {
            ArrowItem *arrow = new ArrowItem(color, thickness * 1.4, csiItem);
            new HandleItem(mark, projection, mask, assembly, arrow, csiItem);
        }
    }
}

void PartMarks::addToMenu(QMenu &menu, CsiItem *csiItem, const QPointF &position)
{
    // actions of the menu that was shown before
    delete frameAction;
    delete offsetAction;
    frameAction = offsetAction = nullptr;

    Step *step = csiItem->step;
    if (!step || step->displayStep != DT_DEFAULT)
        return;
    const Projection projection = Projection::read(step->pngName);
    if (!projection.isValid() || lpub->viewerStepKey != step->viewerStepKey)
        return;

    // the parts are found in the model of the 3D viewer, it can still have another step or a part of the parts list
    const auto isLoaded = [step] () {
        Project *project = lcGetActiveProject();
        return project && project->GetImageType() == static_cast<int>(Options::CSI) && project->GetStepKey() == step->viewerStepKey;
    };
    if (!isLoaded() && (!step->loadTheViewer() || !isLoaded()))
        return;
    const lcPiece *piece = pieceAt(projection, position);
    // the 3D viewer has the part only aside, but it can also be visible in its place
    if (const lcPiece *inPlace = pieceInPlaceAt(step, csiItem->pixmap().size(), position))
        piece = inPlace;
    if (!piece)
        return;

    const int line = partLine(step, piece);
    QString name = QString::fromLatin1(piece->mPieceInfo->m_strDescription).simplified();
    if (isOnlySubmodel(step)) // the name of the submodel, not of the part in it
        name = QFileInfo(SubmodelPages::tokens(gui->readLine(Where(step->topOfStep().modelName, line))).value(14)).completeBaseName();
    const Where top = step->topOfStep(), bottom = step->bottomOfStep();
    const bool possible = line >= top.lineNumber && line <= bottom.lineNumber;
    menuPart = Where(top.modelName, line);
    menuStep = step;
    const PartMark mark = possible ? read(menuPart) : PartMark();

    menu.addSeparator();
    frameAction = new QAction(QObject::tr("Highlight %1 with a Frame").arg(name), gui);
    frameAction->setCheckable(true);
    frameAction->setChecked(mark.frame);
    offsetAction = new QAction(QObject::tr("Move %1 Aside with an Arrow...").arg(name), gui);
    offsetAction->setCheckable(true);
    offsetAction->setChecked(mark.hasOffset());
    for (QAction *action : { frameAction, offsetAction }) {
        action->setEnabled(possible);
        action->setStatusTip(!possible ? QObject::tr("Only parts that are added in this step can be highlighted")
                             : action == frameAction ? QObject::tr("Show a frame around this part in this step")
                             : QObject::tr("Show this part away from its place in this step, and set how transparent it is in its place"));
        action->setToolTip(action->statusTip());
        menu.addAction(action);
    }
    menu.setToolTipsVisible(true);
    menu.addSeparator();
}

bool PartMarks::trigger(QAction *action)
{
    if (!action || (action != frameAction && action != offsetAction))
        return false;
    if (action == frameAction)
        toggleFrame({ menuPart });
    else
        moveAside(menuStep, { menuPart });
    return true;
}
