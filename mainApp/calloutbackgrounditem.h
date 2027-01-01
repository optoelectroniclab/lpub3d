 
/****************************************************************************
**
** Copyright (C) 2007-2009 Kevin Clague. All rights reserved.
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.  Please review the following information to ensure GNU
** General Public Licensing requirements will be met:
** http://www.trolltech.com/products/qt/opensource.html
**
** This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING THE
** WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
**
****************************************************************************/

/****************************************************************************
 *
 * The class described in this file is a refined version of the background
 * graphics item class that is used specifically for callouts.
 *
 * Please see lpub.h for an overall description of how the files in LPub3D
 * make up the LPub3D program.
 *
 ***************************************************************************/

#ifndef CALLOUTBACKTROUNDH
#define CALLOUTBACKTROUNDH

#include "backgrounditem.h"
#include "resize.h"

class Callout;

/*
 * The size of a callout results from its content. Resizing it with the mouse scales the images of
 * the assemblies and parts so that the callout has this size.
 */
class CalloutBackgroundItem : public PlacementBackgroundItem, public AbstractResize
{
public:
  Callout            *callout;
  CalloutMeta         calloutMeta;
  QRect               calloutRect;
  QRect               csiRect;
  BoolMeta           *perStep;
  AllocMeta          *alloc;
  PageMeta           *page;

  QGraphicsView      *view;
  QGraphicsTextItem  *cursor;

  CalloutBackgroundItem(
    Callout       *_callout,
    QRect         &_calloutRect,
    QRect         &_csiRect,
    PlacementType  parentRelativeType,
    Meta          *meta,
    int            submodelLevel,
    QString        _path,
    QGraphicsItem *parent,
    QGraphicsView *_view);

  void setPos(float x, float y)
  {
    QGraphicsPixmapItem::setPos(x,y);
  }

  void placeGrabbers() override;
  void stepSelected();          // an assembly was selected: a group of steps can also be resized then
  void whichGrabber(int which) override;
  void resize(QPointF grabbed) override;
  void change() override;
  QGraphicsItem *myParentItem() override
  {
    return parentItem();
  }

protected:
  QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;
  void keyPressEvent(QKeyEvent *event) override;
  virtual void contextMenuEvent(QGraphicsSceneContextMenuEvent *event);
  virtual void mouseMoveEvent(QGraphicsSceneMouseEvent *event);
  virtual void mousePressEvent(QGraphicsSceneMouseEvent *event);
  void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event) override;
  virtual void mouseReleaseEvent(QGraphicsSceneMouseEvent *event);
  virtual void hoverEnterEvent(QGraphicsSceneHoverEvent* event);
  virtual void hoverLeaveEvent(QGraphicsSceneHoverEvent* event);
  virtual void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget);
  bool isHovered;
  bool mouseIsDown;

private:
  void   storePlacement();
  void   storePosition();       // after the item was moved
  void   storeSize(qreal scale);  // after it was resized
  void   placeMoveHandle(bool show);
  MoveHandle *moveHandle = nullptr;   // only for a group of steps, see Callout::joined

  Grabber *grabbers[4];
  QSizeF   resizeBaseSize;
  QPointF  resizeAnchor;    // fixed corner while resizing
  qreal    resizeScale;
};
#endif
