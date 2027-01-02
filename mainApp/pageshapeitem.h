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
 * An arrow or a rectangle on the page, see pageshapes.h. It can be moved with
 * the mouse and has grips for its size when it is selected.
 *
 * Two objects are on the page: the drawing, which can be behind the steps, and
 * its outline. The outline is always in front, so a shape behind a step can
 * still be selected.
 *
 ***************************************************************************/

#ifndef PAGESHAPEITEM_H
#define PAGESHAPEITEM_H

#include <QGraphicsObject>
#include <QList>

#include "pageshapes.h"
#include "resize.h"
#include "where.h"

class PageShapeItem : public QGraphicsObject, public AbstractResize
{
public:
    /* page is the size of the page in pixels, here the line of the shape */
    PageShapeItem(const PageShape &shape, const Where &here, const QSizeF &page, QGraphicsItem *parent);

    /* a shape with the colors and line width that were used last, its tip or first corner is at this point (0..1) */
    static PageShape newShape(PageShape::Kind kind, const QPointF &point);

    /* select the shape in this line when the page is displayed the next time */
    static void selectNext(const Where &here);

    /* the name for the user */
    static QString name(PageShape::Kind kind);

    QRectF boundingRect() const override { return mOutline.boundingRect(); }
    QPainterPath shape() const override { return mOutline; }
    void paint(QPainter *, const QStyleOptionGraphicsItem *, QWidget *) override {}

    void placeGrabbers() override;
    void resize(QPointF scenePos) override;
    void change() override;
    QGraphicsItem *myParentItem() override { return parentItem(); }

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    class Drawing;

    void setShape(const PageShape &shape);
    void edit();
    void remove();
    void store();

    PageShape        mShape;
    PageShape        mPressed;      // when the mouse button was pressed
    Where            mHere;
    QSizeF           mPage;
    QPainterPath     mOutline;
    Drawing         *mDrawing;
    QList<Grabber *> mGrips;
};

#endif // PAGESHAPEITEM_H
