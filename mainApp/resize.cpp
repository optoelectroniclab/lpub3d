 
/****************************************************************************
**
** Copyright (C) 2007-2009 Kevin Clague. All rights reserved.
** Copyright (C) 2015 - 2025 Trevor SANDY. All rights reserved.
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

#include <QMenu>
#include <QAction>
#include "pageinserts.h"
#include "resize.h"
#include <QCursor>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include "metaitem.h"
#include "scaledialog.h"
#include "step.h"
#include "ranges.h"
#include "color.h"
#include "commonmenus.h"
#include "lpub_object.h"
#include "pagebackgrounditem.h"
#include "lpub.h"

qreal AbstractResize::grabsize = 0.125; // inches

RectPlacement constAspectRatioResizePlacement[] =
{ TopLeftOutsideCorner, 
  TopRightOutsideCorner, 
  BottomRightOutsideCorner, 
  BottomLeftOutsideCorner};

void ResizeRect::placeGrabbers()
{
  QRectF rect = currentRect();
  int    left = rect.left();
  int    top  = rect.top();
  int    width = rect.width();
  int    height = rect.height();
  
  points[0] = QPointF(left,top);
  points[1] = QPointF(left + width, top);
  points[2] = QPointF(left + width, top + height);
  points[3] = QPointF(left, top + height);
  
  if (grabbers[0] == nullptr) {
    for (int i = 0; i < numGrabbers; i++) {
      grabbers[i] = new Grabber(constAspectRatioResizePlacement[i],
                               this,myParentItem());
    }
  }
  for (int i = 0; i < numGrabbers; i++) {
    grabbers[i]->setPos(points[i].x()-grabSize()/2,points[i].y()-grabSize()/2);
  }
}

void ResizeConstAspectRect::resize(QPointF grabbed)
{
  // recalculate corners Y

  switch (selectedGrabber) {
    case TopLeftOutsideCorner:
    case TopRightOutsideCorner:
      points[0].setY(grabbed.y());
      points[1].setY(grabbed.y());
    break;
    case BottomRightOutsideCorner:
    case BottomLeftOutsideCorner:
      points[2].setY(grabbed.y());
      points[3].setY(grabbed.y());
    break;
    default:
    break;
  }

  qreal  rawWidth, rawHeight;

  switch (selectedGrabber) {
    case TopLeftOutsideCorner:
    case BottomLeftOutsideCorner:
      points[0].setX(grabbed.x());
      points[3].setX(grabbed.y());
    break;
    case TopRightOutsideCorner:
    case BottomRightOutsideCorner:
      points[1].setX(grabbed.x());
      points[2].setX(grabbed.x());
    break;
    default:
    break;
  }
 
  switch (selectedGrabber) {
    case TopLeftOutsideCorner:
      rawWidth = points[2].x() - grabbed.x();
      rawHeight = points[2].y() - grabbed.y();
    break;
    case TopRightOutsideCorner:
      rawWidth = grabbed.x()-points[3].x();
      rawHeight = points[3].y() - grabbed.y();
    break;
    case BottomRightOutsideCorner:
      rawWidth = grabbed.x() - points[0].x();
      rawHeight = grabbed.y() - points[0].y();
    break;
    default:
      rawWidth = points[1].x() - grabbed.x();
      rawHeight = grabbed.y() - points[1].y();
    break;
  }
  
  if (rawWidth > 0 && rawHeight > 0) {

    // Force aspect ratio to match original aspect ratio of picture
    // ratio = width/height
    // width = height * ratio
    
    qreal width = rawHeight * size[0]/size[1];
    qreal height = rawWidth * size[1]/size[0];
    
    if (width * rawHeight < rawWidth * height) {
      height = rawHeight;
    } else {
      width = rawWidth;
    }
    
    // Place the scaled box

    switch (selectedGrabber) {
      case TopLeftOutsideCorner:
        setNewPos(points[2].x()-width,points[2].y()-height);
      break;
      case TopRightOutsideCorner:
        setNewPos(points[3].x(),points[3].y()-height);
      break;
      case BottomRightOutsideCorner:
        setNewPos(points[0].x(),points[0].y());
      break;
      default:
        setNewPos(points[1].x()-width,points[1].y());
      break;
    }
    
    // Calculate corners
    
    points[0] = currentPos();
    points[1] = QPointF(currentPos().x() + width,currentPos().y());
    points[2] = currentPos() + QPointF(width,height);
    points[3] = QPointF(currentPos().x(),currentPos().y()+height);
  
    for (int i = 0; i < 4; i++) {
      grabbers[i]->setPos(points[i].x()-grabSize()/2,points[i].y()-grabSize()/2);
    }
    
    // Unscale from last time

    setScale(1.0/oldScale,1.0/oldScale);
    
    // Scale it to the new scale
    
    oldScale = width/size[0];
    setScale(oldScale,oldScale);
    sizeChanged = true;
  }
}


//------------------PixMap-------------------------//

ResizePixmapItem::ResizePixmapItem()
{
  setTransformationMode(Qt::SmoothTransformation);
}

QRectF ResizePixmapItem::currentRect()
{
  return sceneBoundingRect();
}

QPointF ResizePixmapItem::currentPos()
{
  return pos();
}

void ResizePixmapItem::setNewPos(qreal x, qreal y)
{
  setPos(x,y);
}

void ResizePixmapItem::setScale(qreal x, qreal y)
{
  setTransform(QTransform::fromScale(x,y),true);
}

void ResizePixmapItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{     
  position = pos();
  positionChanged = false;
  if (event->button() == Qt::LeftButton) {
    placeGrabbers();
  }
  QGraphicsItem::mousePressEvent(event);
} 
  
void ResizePixmapItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{ 
  positionChanged = true;
  if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
    placeGrabbers();
  }
  QGraphicsItem::mouseMoveEvent(event);
}

void ResizePixmapItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  QGraphicsItem::mouseReleaseEvent(event);
  if (event->button() == Qt::LeftButton) {
    if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
      change();
    }
  }
}

QVariant ResizePixmapItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
  if (grabbers[0] && change == ItemSelectedChange) {
    for (int i = 0; i < numGrabbers; i++) {
      grabbers[i]->setVisible(value.toBool());
    }
  }
  return QGraphicsItem::itemChange(change,value);
}

//------------------Text-------------------------//

ResizeTextItem::ResizeTextItem(QGraphicsItem *parent)
: QGraphicsTextItem(parent)
{
}

QRectF ResizeTextItem::currentRect()
{
  return sceneBoundingRect();
}

QPointF ResizeTextItem::currentPos()
{
  return pos();
}

void ResizeTextItem::setNewPos(qreal x, qreal y)
{
  setPos(x,y);
}

void ResizeTextItem::setScale(qreal x, qreal y)
{
  setTransform(QTransform::fromScale(x,y),true);
}

void ResizeTextItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
  position = pos();
  positionChanged = false;
  if (event->button() == Qt::LeftButton) {
    placeGrabbers();
  }
  QGraphicsItem::mousePressEvent(event);
}

void ResizeTextItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
  positionChanged = true;
  if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
    placeGrabbers();
  }
  QGraphicsItem::mouseMoveEvent(event);
}

void ResizeTextItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  if (event->button() == Qt::LeftButton) {
    if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
      change();
    }
  }
  QGraphicsItem::mouseReleaseEvent(event);
}

QVariant ResizeTextItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
  if (grabbers[0] && change == ItemSelectedChange) {
    for (int i = 0; i < numGrabbers; i++) {
      grabbers[i]->setVisible(value.toBool());
    }
  }
  return QGraphicsItem::itemChange(change,value);
}

//-----------------------------------------------------------
//-----------------------------------------------------------

InsertPixmapItem::InsertPixmapItem(
  QPixmap    &pixmap,
  InsertMeta meta,
  QGraphicsItem *parent)
  : meta(meta)
{
  setPixmap(pixmap);
  setParentItem(parent);
  
  size[0] = int(pixmap.width() * meta.value().picScale);
  size[1] = int(pixmap.height()* meta.value().picScale);

  setFlag(QGraphicsItem::ItemIsSelectable,true);
  setFlag(QGraphicsItem::ItemIsMovable,true);
  setFlag(QGraphicsItem::ItemIsFocusable,true);
  setData(ObjectId, InsertPixmapObj);
  setToolTip(QObject::tr("Picture [%1 x %2 px] - right-click to modify").arg(size[0]).arg(size[1]));
  setZValue(INSERTPIXMAP_ZVALUE_DEFAULT);

  margin.setValues(0.0,0.0);
}

void InsertPixmapItem::change()
{
  if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
    if (positionChanged || sizeChanged) {

      beginMacro(QString("Resize"));
      
      InsertData insertData = meta.value();
      
      qreal topLeft[2] = { sceneBoundingRect().left(),  sceneBoundingRect().top() };
      qreal size[2]    = { sceneBoundingRect().width(), sceneBoundingRect().height() };

      PlacementData pld;

      pld.placement    = TopLeft;
      pld.justification    = Center;
      pld.relativeTo      = PageType;
      pld.preposition   = Inside;

      calcOffsets(pld,insertData.offsets,topLeft,size);

      insertData.picScale *= oldScale;
      meta.setValue(insertData);
      
      changeInsertOffset(&meta);
      
      endMacro();
    }
  }
}

void InsertPixmapItem::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
  QMenu menu;
  const QString name      = QObject::tr("Picture");

  QAction *changeAction   = menu.addAction(QIcon(":/resources/addpicture.png"), QObject::tr("Change Picture..."));

  QAction *deleteAction   = lpub->getAct("deleteImageAction.1");
  commonMenus.addAction(deleteAction,menu,name);

  QAction *selectedAction = menu.exec(event->screenPos());

  if (selectedAction == nullptr) {
    return;
  }

  if (selectedAction == deleteAction) {
      deleteMeta(meta.here());
  } else if (selectedAction == changeAction) {
      InsertData insertData = meta.value();
      const QString picture = PageInserts::selectPicture(insertData.picName);
      if (picture.isEmpty())
          return;
      // the new picture gets the place and the size of the old one
      const double scale = PageInserts::scaleToFit(picture, sceneBoundingRect().size());
      if (scale <= 0.0)
          return;
      insertData.picName  = picture;
      insertData.picScale = float(scale);
      meta.setValue(insertData);
      beginMacro("ChangePicture");
      changeInsertOffset(&meta);
      endMacro();
  }
}

void InsertPixmapItem::keyPressEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Delete && !(event->modifiers() & ~Qt::KeypadModifier)) {
    event->accept();
    beginMacro("DeletePicture");
    deleteMeta(meta.here());
    endMacro();
    return; // the page is redrawn, do not touch this item anymore
  }
  event->ignore();
}

/* ---- cursor and handle symbols ---- */

QCursor Grabber::cropCursor()
{
  // two angles that overlap, as on a cropping tool
  const qreal scale = qApp->devicePixelRatio();
  const int   size  = 32;
  QPixmap pixmap(qRound(size * scale), qRound(size * scale));
  pixmap.setDevicePixelRatio(scale);
  pixmap.fill(Qt::transparent);
  QPainterPath path;
  path.moveTo(9, 3);
  path.lineTo(9, 23);
  path.lineTo(29, 23);
  path.moveTo(3, 9);
  path.lineTo(23, 9);
  path.lineTo(23, 29);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(QPen(Qt::white, 5.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
  painter.drawPath(path);
  painter.setPen(QPen(Qt::black, 2.5, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
  painter.drawPath(path);
  painter.end();
  return QCursor(pixmap, size / 2, size / 2);
}

MoveHandle::MoveHandle(AbstractResize *moved, QGraphicsItem *parentGraphicsItem)
  : Grabber(WhichMove, moved, parentGraphicsItem)
{
  setScreenSize(26.0);
  setCursor(Qt::SizeAllCursor);
}

void MoveHandle::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *)
{
  const qreal r = rect().width() / 2 - 1;
  painter->setRenderHint(QPainter::Antialiasing);
  painter->setPen(QPen(Qt::black, 1.2));
  painter->setBrush(Qt::white);
  painter->drawEllipse(QPointF(), r, r);
  painter->setBrush(Qt::black);
  const qreal tip = r - 2.5, base = tip - 3.5;
  for (int i = 0; i < 4; i++) {
    painter->setPen(QPen(Qt::black, 1.6));
    painter->drawLine(QPointF(), QPointF(0, -base));
    painter->setPen(Qt::NoPen);
    painter->drawPolygon(QPolygonF() << QPointF(0, -tip) << QPointF(-3.2, -base) << QPointF(3.2, -base));
    painter->rotate(90);
  }
}
