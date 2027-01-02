/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "pageshapeitem.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGraphicsScene>
#include <QGraphicsSceneContextMenuEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QTimer>

#include <cmath>
#include <functional>

#include "backgrounditem.h"
#include "lpub.h"
#include "metaitem.h"

namespace {

const double MmPerInch = 25.4;

const double DrawingZ = 600.0;      // in front of the pictures
const double BehindZ  = -2.5;       // between the page and the step group
const double OutlineZ = 1001.0;
const double GripZ    = 2000.0;

enum Grip { GripFrom = 2001, GripTo, GripSize };

const RectPlacement RectangleGrips[] = { TopLeftOutsideCorner, TopOutside, TopRightOutsideCorner, RightOutside,
                                         BottomRightOutsideCorner, BottomOutside, BottomLeftOutsideCorner, LeftOutside };

PageShape lastStyle[2];
bool      lastStyleSet[2] = { false, false };
Where     selectedNext;
bool      selectsNext = false;

void copyStyle(PageShape &to, const PageShape &from)
{
    to.size      = from.size;
    to.line      = from.line;
    to.lineWidth = from.lineWidth;
    to.fill      = from.fill;
}

/* The page is drawn again, which deletes the item: do it when its event is finished. */
void changeLater(const QString &macro, const std::function<void(MetaItem &)> &change)
{
    QTimer::singleShot(0, gui, [macro, change]() {
        MetaItem mi;
        mi.beginMacro(macro);
        change(mi);
        mi.endMacro();
    });
}

/* button that shows a color and selects another one */
class ColorButton : public QPushButton
{
public:
    ColorButton(const QColor &color, const QString &title, const std::function<void()> &changed)
        : mColor(color)
    {
        showColor();
        connect(this, &QPushButton::clicked, this, [this, title, changed]() {
            const QColor color = QColorDialog::getColor(mColor, this, title, QColorDialog::ShowAlphaChannel);
            if (color.isValid()) {
                mColor = color;
                showColor();
                changed();
            }
        });
    }
    QColor color() const { return mColor; }

private:
    void showColor()
    {
        QPixmap pixmap(48, 16);
        pixmap.fill(Qt::white);
        QPainter painter(&pixmap);
        painter.fillRect(pixmap.rect(), mColor);
        painter.setPen(Qt::gray);
        painter.drawRect(pixmap.rect().adjusted(0, 0, -1, -1));
        painter.end();
        setIcon(pixmap);
        setIconSize(pixmap.size());
        setText(mColor.name(mColor.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb));
    }

    QColor mColor;
};

/* colors and line width, preview is called for every change */
bool editStyle(PageShape &shape, const std::function<void(const PageShape &)> &preview)
{
    QDialog dialog(gui);
    dialog.setWindowTitle(QObject::tr("%1 Colors and Line Width").arg(PageShapeItem::name(shape.kind)));

    std::function<void()> changed;
    const auto notify = [&changed]() { if (changed) changed(); };

    ColorButton *line = new ColorButton(shape.line.isValid() ? shape.line : QColor(Qt::black), QObject::tr("Line Color"), notify);
    line->setObjectName("shapeLineColor");
    QDoubleSpinBox *width = new QDoubleSpinBox;
    width->setObjectName("shapeLineWidth");
    width->setRange(0.0, 20.0);
    width->setDecimals(2);
    width->setSingleStep(0.1);
    width->setSuffix(" mm");
    width->setSpecialValueText(QObject::tr("No Line"));
    width->setValue(shape.lineWidth * MmPerInch);
    QCheckBox *filled = new QCheckBox(QObject::tr("Filled"));
    filled->setObjectName("shapeFilled");
    filled->setChecked(shape.isFilled());
    ColorButton *fill = new ColorButton(shape.isFilled() ? shape.fill : QColor(Qt::white), QObject::tr("Fill Color"), notify);
    fill->setObjectName("shapeFillColor");
    fill->setEnabled(shape.isFilled());

    QHBoxLayout *fillLayout = new QHBoxLayout;
    fillLayout->addWidget(filled);
    fillLayout->addWidget(fill, 1);
    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QFormLayout *layout = new QFormLayout(&dialog);
    layout->addRow(QObject::tr("Line color"), line);
    layout->addRow(QObject::tr("Line width"), width);
    layout->addRow(QObject::tr("Background"), fillLayout);
    layout->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    const PageShape old = shape;
    changed = [&]() {
        shape.line = line->color();
        if (qAbs(width->value() - old.lineWidth * MmPerInch) > 0.006)
            shape.lineWidth = width->value() / MmPerInch;
        else
            shape.lineWidth = old.lineWidth;    // not rounded
        shape.fill = filled->isChecked() ? fill->color() : QColor();
        fill->setEnabled(filled->isChecked());
        // something must be visible
        buttons->button(QDialogButtonBox::Ok)->setEnabled(shape.isFilled() || (shape.lineWidth > 0.0 && shape.line.alpha() > 0));
        preview(shape);
    };
    QObject::connect(width, QOverload<double>::of(&QDoubleSpinBox::valueChanged), &dialog, notify);
    QObject::connect(filled, &QCheckBox::toggled, &dialog, notify);

    if (dialog.exec() == QDialog::Accepted)
        return true;
    shape = old;
    preview(shape);
    return false;
}

} // namespace

/* what is visible. The mouse events are for the outline. */
class PageShapeItem::Drawing : public QGraphicsPathItem
{
public:
    Drawing(PageShapeItem *owner, QGraphicsItem *parent) : QGraphicsPathItem(parent), mOwner(owner)
    {
        setData(ObjectId, UndefinedObj);
    }

    QPainterPath shape() const override
    {
        return mOwner->mShape.isFilled() ? path() : QPainterPath();
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(pen());
        // a background for an export with all backgrounds white
        const bool white = BackgroundItem::exportWhiteBoxes && mOwner->mShape.behind && mOwner->mShape.isFilled();
        painter->setBrush(white ? QBrush(Qt::white) : brush());
        painter->drawPath(path());
    }

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override { mOwner->mousePressEvent(event); }
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override { mOwner->mouseMoveEvent(event); }
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override { mOwner->mouseReleaseEvent(event); }
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override { mOwner->mouseDoubleClickEvent(event); }
    void contextMenuEvent(QGraphicsSceneContextMenuEvent *event) override { mOwner->contextMenuEvent(event); }

private:
    PageShapeItem *mOwner;
};

PageShapeItem::PageShapeItem(const PageShape &shape, const Where &here, const QSizeF &page, QGraphicsItem *parent)
    : QGraphicsObject(parent), mHere(here), mPage(page), mDrawing(new Drawing(this, parent))
{
    setFlags(ItemIsSelectable | ItemIsFocusable | ItemSendsGeometryChanges);
    setData(ObjectId, UndefinedObj);
    setZValue(OutlineZ);
    setCursor(Qt::SizeAllCursor);
    const QString tip = QObject::tr("%1 - drag to move, right-click to modify").arg(name(shape.kind));
    setToolTip(tip);
    mDrawing->setToolTip(tip);
    setShape(shape);

    if (selectsNext && !Gui::exporting() && selectedNext.modelName == here.modelName && selectedNext.lineNumber == here.lineNumber) {
        selectsNext = false;
        QTimer::singleShot(0, this, [this]() {
            setSelected(true);
            setFocus();
        });
    }
}

PageShape PageShapeItem::newShape(PageShape::Kind kind, const QPointF &point)
{
    PageShape shape;
    shape.kind = kind;
    if (lastStyleSet[kind])
        copyStyle(shape, lastStyle[kind]);
    else if (kind == PageShape::Arrow)
        shape.fill = Qt::white;

    const QSizeF size = kind == PageShape::Arrow ? QSizeF(0.15, 0.0) : QSizeF(0.25, 0.2);
    const double margin = 0.02;
    if (kind == PageShape::Arrow) {
        // the tip where the menu was opened
        shape.to   = QPointF(qBound(margin + size.width(), point.x(), 1.0 - margin), qBound(margin, point.y(), 1.0 - margin));
        shape.from = shape.to - QPointF(size.width(), 0.0);
    } else {
        shape.from = QPointF(qBound(margin, point.x(), 1.0 - margin - size.width()),
                             qBound(margin, point.y(), 1.0 - margin - size.height()));
        shape.to   = shape.from + QPointF(size.width(), size.height());
    }
    return shape;
}

void PageShapeItem::selectNext(const Where &here)
{
    selectedNext = here;
    selectsNext  = true;
}

QString PageShapeItem::name(PageShape::Kind kind)
{
    return kind == PageShape::Arrow ? QObject::tr("Arrow") : QObject::tr("Rectangle");
}

void PageShapeItem::setShape(const PageShape &shape)
{
    prepareGeometryChange();
    mShape = shape;
    const double width = shape.lineWidth * resolution();
    mDrawing->setPath(shape.path(mPage, resolution()));
    mDrawing->setPen(width > 0.0 && shape.line.isValid() ? QPen(shape.line, width, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin) : QPen(Qt::NoPen));
    mDrawing->setBrush(shape.isFilled() ? QBrush(shape.fill) : QBrush(Qt::NoBrush));
    mDrawing->setZValue(shape.behind ? BehindZ : DrawingZ);
    // thin lines can also be clicked
    QPainterPathStroker stroker;
    stroker.setWidth(qMax(width, 0.1 * resolution()));
    mOutline = stroker.createStroke(mDrawing->path());
    placeGrabbers();
}

void PageShapeItem::placeGrabbers()
{
    if (mGrips.isEmpty()) {
        if (!isSelected())
            return;
        QList<int> grips;
        if (mShape.kind == PageShape::Arrow)
            grips << GripFrom << GripTo << GripSize;
        else
            for (const RectPlacement grip : RectangleGrips)
                grips << grip;
        for (const int which : grips) {
            Grabber *grip = new Grabber(which, this, parentItem());
            grip->setData(ObjectId, UndefinedObj);
            grip->setScreenSize();
            grip->setZValue(GripZ);
            if (mShape.kind == PageShape::Arrow) {
                grip->setCursor(Qt::CrossCursor);
                grip->setToolTip(which == GripSize ? QObject::tr("Drag to change the width of the arrow")
                                                   : QObject::tr("Drag to move this end, with Shift in steps of 45°"));
            }
            mGrips << grip;
        }
    }
    const QRectF rect = mDrawing->path().boundingRect();
    for (Grabber *grip : mGrips) {
        QPointF point = rect.center();
        switch (grip->which) {
        case GripFrom:                  point = QPointF(mShape.from.x() * mPage.width(), mShape.from.y() * mPage.height()); break;
        case GripTo:                    point = QPointF(mShape.to.x() * mPage.width(), mShape.to.y() * mPage.height());     break;
        case GripSize:                  point = mShape.headCorner(mPage, resolution()); break;
        case TopLeftOutsideCorner:      point = rect.topLeft();      break;
        case TopRightOutsideCorner:     point = rect.topRight();     break;
        case BottomRightOutsideCorner:  point = rect.bottomRight();  break;
        case BottomLeftOutsideCorner:   point = rect.bottomLeft();   break;
        case TopOutside:                point.setY(rect.top());      break;
        case BottomOutside:             point.setY(rect.bottom());   break;
        case LeftOutside:               point.setX(rect.left());     break;
        case RightOutside:              point.setX(rect.right());    break;
        default:                        break;
        }
        grip->setPos(point);
        grip->setVisible(isSelected());
    }
}

void PageShapeItem::resize(QPointF scenePos)
{
    const QPointF pixel = mapFromScene(scenePos);
    const QPointF point(pixel.x() / mPage.width(), pixel.y() / mPage.height());
    PageShape shape = mShape;
    if (shape.kind == PageShape::Arrow) {
        if (selectedGrabber == GripSize) {
            // the head is as wide as the distance from the line of the arrow
            const QPointF from(shape.from.x() * mPage.width(), shape.from.y() * mPage.height());
            const QPointF line = QPointF(shape.to.x() * mPage.width(), shape.to.y() * mPage.height()) - from;
            const QPointF distance = pixel - from;
            const double length = std::hypot(line.x(), line.y());
            if (length > 0.0)
                shape.size = qBound(0.04, 2.0 * qAbs(line.x() * distance.y() - line.y() * distance.x()) / length / resolution(), 5.0);
        } else {
            QPointF &end = selectedGrabber == GripFrom ? shape.from : shape.to;
            const QPointF other = selectedGrabber == GripFrom ? shape.to : shape.from;
            end = point;
            if (QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier)) {
                const QPointF centre(other.x() * mPage.width(), other.y() * mPage.height());
                const QPointF line = pixel - centre;
                const double step = std::atan(1.0);     // 45 degrees
                const double angle = std::round(std::atan2(line.y(), line.x()) / step) * step;
                const double length = line.x() * std::cos(angle) + line.y() * std::sin(angle);
                end = other + QPointF(length * std::cos(angle) / mPage.width(), length * std::sin(angle) / mPage.height());
            }
        }
    } else {
        QRectF rect = QRectF(shape.from, shape.to).normalized();
        const double smallest = 0.005;
        const int grip = selectedGrabber;
        if (grip == TopLeftOutsideCorner || grip == LeftOutside || grip == BottomLeftOutsideCorner)
            rect.setLeft(qMin(point.x(), rect.right() - smallest));
        if (grip == TopRightOutsideCorner || grip == RightOutside || grip == BottomRightOutsideCorner)
            rect.setRight(qMax(point.x(), rect.left() + smallest));
        if (grip == TopLeftOutsideCorner || grip == TopOutside || grip == TopRightOutsideCorner)
            rect.setTop(qMin(point.y(), rect.bottom() - smallest));
        if (grip == BottomLeftOutsideCorner || grip == BottomOutside || grip == BottomRightOutsideCorner)
            rect.setBottom(qMax(point.y(), rect.top() + smallest));
        shape.from = rect.topLeft();
        shape.to   = rect.bottomRight();
    }
    sizeChanged = true;
    setShape(shape);
}

void PageShapeItem::change()
{
    if (!sizeChanged)
        return;
    sizeChanged = false;
    if (mShape.kind == PageShape::Arrow && selectedGrabber == GripSize) {
        lastStyle[mShape.kind] = mShape;
        lastStyleSet[mShape.kind] = true;
    }
    store();
}

void PageShapeItem::store()
{
    const Where here = mHere;
    const QString line = "0 !LPUB INSERT SHAPE " + mShape.text();
    if (lpub->ldrawFile.readLine(here.modelName, here.lineNumber) == line)
        return;
    selectNext(here);
    changeLater("ChangeShape", [here, line](MetaItem &mi) { mi.replaceMeta(here, line); });
}

void PageShapeItem::remove()
{
    const Where here = mHere;
    changeLater("DeleteShape", [here](MetaItem &mi) { mi.deleteMeta(here); });
}

void PageShapeItem::edit()
{
    PageShape shape = mShape;
    const QPointer<PageShapeItem> item(this);
    if (!editStyle(shape, [item](const PageShape &changed) { if (item) item->setShape(changed); }) || !item)
        return;
    lastStyle[shape.kind] = shape;
    lastStyleSet[shape.kind] = true;
    store();
}

void PageShapeItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    // the base class is for items that are moved with their position
    if (!isSelected()) {
        scene()->clearSelection();
        setSelected(true);
    }
    setFocus();
    mPressed = mShape;
    event->accept();
}

void PageShapeItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    if (!(event->buttons() & Qt::LeftButton))
        return;
    const QPointF distance = event->scenePos() - event->buttonDownScenePos(Qt::LeftButton);
    QPointF part(distance.x() / mPage.width(), distance.y() / mPage.height());
    // the middle stays on the page
    const QPointF middle = (mPressed.from + mPressed.to) / 2.0;
    part.setX(qBound(-middle.x(), part.x(), 1.0 - middle.x()));
    part.setY(qBound(-middle.y(), part.y(), 1.0 - middle.y()));
    PageShape shape = mPressed;
    shape.from += part;
    shape.to   += part;
    setShape(shape);
}

void PageShapeItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && (mShape.from != mPressed.from || mShape.to != mPressed.to))
        store();
}

void PageShapeItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
    mPressed = mShape;
    event->accept();
    if (event->button() == Qt::LeftButton)
        QTimer::singleShot(0, this, [this]() { edit(); });
}

void PageShapeItem::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
    event->accept();
    if (!isSelected()) {
        scene()->clearSelection();
        setSelected(true);
    }
    const QPointer<PageShapeItem> item(this);
    QMenu menu;
    QAction *editAction   = menu.addAction(QIcon(":/resources/editcolor.png"), QObject::tr("Colors and Line Width..."));
    QAction *behindAction = menu.addAction(mShape.behind ? QIcon(":/resources/bringtofront.png") : QIcon(":/resources/sendtoback.png"),
                                           mShape.behind ? QObject::tr("Bring in Front of the Steps") : QObject::tr("Send Behind the Steps"));
    menu.addSeparator();
    QAction *deleteAction = menu.addAction(QIcon(":/resources/delete.png"), QObject::tr("Delete %1").arg(name(mShape.kind)));
    QAction *selected = menu.exec(event->screenPos());
    if (!selected || !item)
        return;
    if (selected == editAction) {
        edit();
    } else if (selected == behindAction) {
        PageShape shape = mShape;
        shape.behind = !shape.behind;
        setShape(shape);
        store();
    } else if (selected == deleteAction) {
        remove();
    }
}

void PageShapeItem::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Delete && !(event->modifiers() & ~Qt::KeypadModifier)) {
        event->accept();
        remove();
    } else {
        event->ignore();
    }
}

QVariant PageShapeItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemSelectedHasChanged)
        placeGrabbers();
    return QGraphicsObject::itemChange(change, value);
}
