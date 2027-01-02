 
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

/****************************************************************************
 *
 * The class described in this file is a refined version of the background
 * graphics item class that is used specifically for callouts.
 *
 * Please see lpub.h for an overall description of how the files in LPub3D
 * make up the LPub3D program.
 *
 ***************************************************************************/
#include <QtWidgets>
#include <QGraphicsView>

#include "joinedpages.h"
#include "hiddenpages.h"
#include "pageinserts.h"
#include "lpub.h"
#include "callout.h"
#include "range.h"
#include "step.h"
#include "csiitem.h"
#include "calloutbackgrounditem.h"
#include "pointer.h"
#include "calloutpointeritem.h"
#include "commonmenus.h"
#include "submodelusage.h"
#include "positionlock.h"

CalloutBackgroundItem::CalloutBackgroundItem(
  Callout       *_callout,
  QRect         &_calloutRect,
  QRect         &_csiRect,
  PlacementType  parentRelativeType,
  Meta          *meta,
  int            submodelLevel,
  QString        _path,
  QGraphicsItem *parent,
  QGraphicsView *_view)
    : isHovered(false)
    , mouseIsDown(false)
    , grabbers{}
    , resizeScale(1.0)
{
  callout     = _callout;
  view        = _view;
  calloutRect = _calloutRect;
  csiRect     = _csiRect;

  QPixmap *pixmap = new QPixmap(_calloutRect.width(),_calloutRect.height());
  QString toolTip = QObject::tr("Callout %1 [%2 x %3 px] - right-click to modify")
                            .arg(_path)
                            .arg(_calloutRect.width())
                            .arg(_calloutRect.height());;

  //gradient settings
  if (meta->LPub.callout.background.value().gsize[0] == 0 &&
      meta->LPub.callout.background.value().gsize[1] == 0) {
      meta->LPub.callout.background.value().gsize[0] = pixmap->width();
      meta->LPub.callout.background.value().gsize[1] = pixmap->width();
      QSize gSize(meta->LPub.callout.background.value().gsize[0],
          meta->LPub.callout.background.value().gsize[1]);
      int h_off = gSize.width() / 10;
      int v_off = gSize.height() / 8;
      meta->LPub.callout.background.value().gpoints << QPointF(gSize.width() / 2, gSize.height() / 2)
                                                    << QPointF(gSize.width() / 2 - h_off, gSize.height() / 2 - v_off);
    }

  setBackground(pixmap,
                CalloutType,
                parentRelativeType,
                meta->LPub.callout.placement,
                meta->LPub.callout.background,
                meta->LPub.callout.border,
                meta->LPub.callout.margin,
                meta->LPub.callout.subModelColor,
                submodelLevel,
                toolTip);
  setPixmap(*pixmap);
  delete pixmap;
  setParentItem(parent);

  calloutMeta = meta->LPub.callout;
  perStep = &calloutMeta.pli.perStep;
  alloc   = &calloutMeta.alloc;
  page    = &meta->LPub.page;

  setFlag(QGraphicsItem::ItemIsSelectable,true);
  setFlag(QGraphicsItem::ItemIsMovable,true);
  setFlag(QGraphicsItem::ItemIsFocusable, true);
  setData(ObjectId, CalloutBackgroundObj);
  setZValue(CALLOUTBACKGROUND_ZVALUE_DEFAULT);
  setAcceptHoverEvents(true);

  if (callout->joined) {
    // the same as the step group next to it
    setShapeMode(QGraphicsPixmapItem::BoundingRectShape);   // it is transparent
    setToolTip(QObject::tr("Steps Group [%1 x %2 px] - right-click to modify")
                           .arg(_calloutRect.width()).arg(_calloutRect.height()));
  }
}

void CalloutBackgroundItem::contextMenuEvent(
  QGraphicsSceneContextMenuEvent *event)
{
  QMenu menu;
  QString name = callout->joined ? QObject::tr("Step Group") : QObject::tr("Callout");

  QAction *placementAction     = lpub->getAct("placementAction.1");
  PlacementData placementData  = callout->meta.LPub.callout.placement.value();
  placementAction->setWhatsThis(commonMenus.naturalLanguagePlacementWhatsThis(CalloutType,placementData,name));
  commonMenus.addAction(placementAction,menu,name);

  QAction *allocAction         = nullptr;
  QAction *perStepAction       = nullptr;
  if (calloutMeta.begin.value() == CalloutBeginMeta::Unassembled) {

    if (callout->allocType() == Vertical) {
      allocAction              = lpub->getAct("displayRowsAction.1");
    } else {
      allocAction              = lpub->getAct("displayColumnsAction.1");
    }
    commonMenus.addAction(allocAction,menu,name);

    if (callout->meta.LPub.callout.pli.perStep.value()) {
      perStepAction            = lpub->getAct("noPartsListAction.1");
    } else {
      perStepAction            = lpub->getAct("partsListAction.1");
    }
    commonMenus.addAction(perStepAction,menu,callout->joined ? QObject::tr("Step") : name);
  }

  // a group of steps has no background and no border
  QAction *backgroundAction    = nullptr;
  QAction *borderAction        = nullptr;
  QAction *subModelColorAction = nullptr;
  if (!callout->joined) {
    backgroundAction           = lpub->getAct("backgroundAction.1");
    commonMenus.addAction(backgroundAction,menu,name);

    borderAction               = lpub->getAct("borderAction.1");
    commonMenus.addAction(borderAction,menu,name);

    subModelColorAction        = lpub->getAct("subModelColorAction.1");
    commonMenus.addAction(subModelColorAction,menu,name);
  }

  QAction *marginAction        = lpub->getAct("marginAction.1");
  commonMenus.addAction(marginAction,menu,name);

  QAction *rotateAction        = nullptr;
  QAction *unCalloutAction     = nullptr;
  if (calloutMeta.begin.value() == CalloutBeginMeta::Unassembled) {
    unCalloutAction            = lpub->getAct("unpackCalloutAction.1");
  } else {
    unCalloutAction            = lpub->getAct("removeCalloutAction.1");
    if (calloutMeta.begin.value() == CalloutBeginMeta::Assembled) {
      rotateAction             = lpub->getAct("rotateCalloutAction.1");
    } else {
      rotateAction             = lpub->getAct("unrotateCalloutAction.1");
    }
    commonMenus.addAction(rotateAction,menu);
  }
  QAction *autoSizeAction      = nullptr;
  QAction *ownPageAction       = nullptr;
  if (callout->joined) {
    autoSizeAction             = menu.addAction(QIcon(":/resources/scale.png"),QObject::tr("Auto-Size Steps"));
    autoSizeAction->setStatusTip(QObject::tr("Show all steps on this page in the same scale, as large as possible"));
    ownPageAction              = menu.addAction(QIcon(":/resources/unpackcallout.png"),QObject::tr("Move to Its Own Page"));
    ownPageAction->setStatusTip(QObject::tr("Show these building steps on their own page instead of together with the other steps"));
  } else {
    commonMenus.addAction(unCalloutAction,menu);
  }

  QAction *addPointerAction    = nullptr;
  if (!callout->joined) {
    addPointerAction           = lpub->getAct("addPointerAction.1");
    commonMenus.addAction(addPointerAction,menu);
  }

  SubmodelUsages::addToMenu(menu,callout->topOfCallout().modelName,
                            callout->topOfCallout().lineNumber,callout->bottomOfCallout().lineNumber);

  PositionLock::addToMenu(menu,this);

  if (callout->joined) {
    PageInserts::addToMenu(menu);
    HiddenPages::addToMenu(menu);
  }

  QAction *selectedAction      = menu.exec(event->screenPos());

  if (selectedAction == nullptr || HiddenPages::trigger(selectedAction) || PageInserts::trigger(selectedAction,&lpub->page,event->scenePos()) || SubmodelUsages::trigger(selectedAction) || PositionLock::trigger(selectedAction)) {
      return;
  } else if (selectedAction == addPointerAction) {
    int pid = callout->pointerList.size()+1;
    Pointer *pointer = new Pointer(pid,callout->topOfCallout(),calloutMeta.pointer);
    /*
    float _loc = 0, _x1 = 0, _y1 = 0;
    float           _x2 = 0, _y2 = 0;
    float           _x3 = 0, _y3 = 0;
    float           _x4 = 0, _y4 = 0;
    float _base = -1, _segments = 1;
    pointer->pointerMeta.setValue(
    PlacementEnc(TopLeft),
    _loc,
    _base,
    _segments,
    _x1,_y1,_x2,_y2,_x3,_y3,_x4,_y4);
    */
    pointer->setPointerAttribInches(calloutMeta.pointerAttrib);
    CalloutPointerItem *calloutPointer = 
      new CalloutPointerItem(callout,pointer,this,view);
    calloutPointer->defaultPointer();

  } else if (selectedAction == perStepAction) {
    changeBool(callout->topOfCallout(),
               callout->bottomOfCallout(),
               &callout->meta.LPub.callout.pli.perStep,true,0,false,false);

  } else if (selectedAction == placementAction) {
    changePlacement(parentRelativeType, 
                    relativeType,
                    QObject::tr("%1 Placement").arg(name),
                    callout->topOfCallout(),
                    callout->bottomOfCallout(),
                    &placement,false,0,false,false);

  } else if (selectedAction == subModelColorAction) {
      changeSubModelColor(QObject::tr("%1 Submodel Color").arg(name),
                       callout->topOfCallout(),
                       callout->bottomOfCallout(),
                       &subModelColor,0,false,false);

  } else if (selectedAction == backgroundAction) {
    changeBackground(QObject::tr("%1 Background").arg(name),
                     callout->topOfCallout(), 
                     callout->bottomOfCallout(),
                     &background,false,0,false);

  } else if (selectedAction == borderAction) {
    changeBorder(QObject::tr("%1 Border").arg(name),
                 callout->topOfCallout(), 
                 callout->bottomOfCallout(),
                 &border,false,0,false);

  } else if (selectedAction == marginAction) {
    changeMargins(QObject::tr("%1 Margins").arg(name),
                  callout->topOfCallout(), 
                  callout->bottomOfCallout(), 
                  &margin,false,0,false);

  } else if (selectedAction == autoSizeAction) {
    JoinedPages::autoSize();
  } else if (selectedAction == ownPageAction) {
    JoinedPages::separate(callout);
  } else if (selectedAction == unCalloutAction) {
    removeCallout(callout->modelName(),
                  callout->topOfCallout(),
                  callout->bottomOfCallout());
  } else if (selectedAction == rotateAction) {
    changeRotation(callout->topOfCallout());
  } else if (selectedAction == allocAction) {
    changeAlloc(callout->topOfCallout(),
                callout->bottomOfCallout(),
                callout->allocMeta(),
                0); // append - default is no
  }
}

void CalloutBackgroundItem::keyPressEvent(QKeyEvent *event)
{
  // Del removes an assembled image from the page
  const Qt::KeyboardModifiers mods = event->modifiers() & ~Qt::KeypadModifier;
  if (event->key() == Qt::Key_Delete && mods == Qt::NoModifier &&
      calloutMeta.begin.value() != CalloutBeginMeta::Unassembled) {
    event->accept();
    removeCallout(callout->modelName(),
                  callout->topOfCallout(),
                  callout->bottomOfCallout());
    return; // the page is redrawn, do not touch this item anymore
  }
  event->ignore();
}

/*
 * When moving a callout, we want the tip of any pointers to stay still.  We
 * need to figure out how much the callout moved, and then compensate 
 */

void CalloutBackgroundItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
  QGraphicsItem::mouseMoveEvent(event);
  // when sliding the callout up, we get negative Y
  // when sliding left of callout base we get negativeX?
  if ((flags() & QGraphicsItem::ItemIsMovable) && isSelected()) {
    QPoint delta(int(position.x() - pos().x() + 0.5),
                 int(position.y() - pos().y() + 0.5));

    if (delta.x() || delta.y()) {
      callout->drawTips(delta,CalloutType);
      positionChanged = true;
      placeGrabbers();
    }
  }
}

/*
 * As the callout moves, the CSI stays in place, yet since the callout is
 * grouped with the pointer, the pointer is moved.
 */

void CalloutBackgroundItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
  mouseIsDown = true;
  positionChanged = false;
  position = pos();
  QGraphicsItem::mousePressEvent(event);
  if (event->button() == Qt::LeftButton)
    placeGrabbers();
}

void CalloutBackgroundItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
  // An assembled image leaves the mouse press to its callout, which therefore also gets
  // the double click. Pass it on so the image can be rotated.
  const QList<QGraphicsItem *> items = scene()->items(event->scenePos());
  for (QGraphicsItem *item : items) {
    if (CsiItem *csiItem = dynamic_cast<CsiItem *>(item)) {
      mouseIsDown = false;
      scene()->sendEvent(csiItem, event);
      event->accept();
      return;
    }
  }
  PlacementBackgroundItem::mouseDoubleClickEvent(event);
}

void CalloutBackgroundItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  mouseIsDown = false;

  QGraphicsPixmapItem::mouseReleaseEvent(event);

  if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable) && positionChanged)
    storePosition();
}

/* the offset changes by the distance from the last position */
void CalloutBackgroundItem::storePosition()
{
  const qreal dX = pos().x() - position.x();
  const qreal dY = pos().y() - position.y();

  gui->beginMacro(QString("DragCallout"));

  if (qAbs(dX) > 0 || qAbs(dY) > 0) {
    PlacementData placementData = placement.value();
    const bool byCsi = placementData.relativeTo == CsiType;
    placementData.offsets[0] += dX / (byCsi ? csiRect.width()  : lpub->pageSize(callout->meta.LPub.page,0));
    placementData.offsets[1] += dY / (byCsi ? csiRect.height() : lpub->pageSize(callout->meta.LPub.page,1));
    placement.setValue(placementData);
    storePlacement();
  }

  gui->endMacro();
}

void CalloutBackgroundItem::storePlacement()
{
  // Update the placement of this callout and drop surplus placement lines (only the last one counts)
  static const QRegularExpression placementRx("^\\s*0\\s+!*LPUB\\s+CALLOUT\\s+PLACEMENT\\s");
  QList<Where> lines;
  for (Where walk = callout->topOfCallout()+1; walk < callout->bottomOfCallout().lineNumber; ++walk) {
    if (lpub->ldrawFile.readLine(walk.modelName,walk.lineNumber).contains(placementRx))
      lines.append(walk);
  }

  if (lines.isEmpty()) {
    changePlacementOffset(callout->topOfCallout(),&placement,CalloutType,false,0);
  } else {
    replaceMeta(lines.takeLast(),placement.format(false,false));
    while (!lines.isEmpty())
      deleteMeta(lines.takeLast());
  }
}

/* ---- resize with grabbers in the corners, the opposite corner stays fixed ---- */

void CalloutBackgroundItem::placeGrabbers()
{
  if (!scene())
    return;
  bool show = isSelected();
  if (callout->joined) {
    const QList<QGraphicsItem *> children = childItems();
    for (QGraphicsItem *child : children)
      show |= child->isSelected() && dynamic_cast<CsiItem *>(child);
  }
  show &= bool(flags() & QGraphicsItem::ItemIsMovable);
  placeMoveHandle(show || isUnderMouse());
  if (!show && !grabbers[0])
    return;
  const QRectF  rect = mapRectToParent(boundingRect());
  const QPointF corners[4] = { rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft() };
  const int     which[4]   = { TopLeftOutsideCorner, TopRightOutsideCorner, BottomRightOutsideCorner, BottomLeftOutsideCorner };
  for (int i = 0; i < 4; i++) {
    if (!grabbers[i]) {
      grabbers[i] = new Grabber(which[i],this,parentItem());
      grabbers[i]->setToolTip(callout->joined ? QObject::tr("Drag to resize the step group") : QObject::tr("Drag to resize the callout"));
      grabbers[i]->setScreenSize();
      if (!parentItem())
        scene()->addItem(grabbers[i]);
    }
    grabbers[i]->setPos(corners[i]);
    grabbers[i]->setVisible(show);
  }
  grabbersVisible = show;
}

void CalloutBackgroundItem::stepSelected()
{
  if (callout->joined)
    placeGrabbers();
}

void CalloutBackgroundItem::placeMoveHandle(bool show)
{
  show &= callout->joined && (flags() & QGraphicsItem::ItemIsMovable);
  if (!moveHandle) {
    if (!show)
      return;
    moveHandle = new MoveHandle(this,this);
    moveHandle->setToolTip(QObject::tr("Drag to move the whole step group"));
  }
  const QRectF rect = boundingRect();
  moveHandle->setPos(rect.center().x(),rect.top());
  moveHandle->setVisible(show);
}

QVariant CalloutBackgroundItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
  if (change == ItemSelectedHasChanged)
    placeGrabbers();
  return PlacementBackgroundItem::itemChange(change,value);
}

void CalloutBackgroundItem::whichGrabber(int which)
{
  selectedGrabber = which;
  sizeChanged     = false;
  resizeScale     = 1.0;
  position        = pos();
  if (which == MoveHandle::WhichMove)
    return;
  resizeBaseSize  = boundingRect().size();
  setTransform(QTransform());
  const QRectF rect = mapRectToParent(boundingRect());
  resizeAnchor = which == TopLeftOutsideCorner     ? rect.bottomRight() :
                 which == TopRightOutsideCorner    ? rect.bottomLeft()  :
                 which == BottomRightOutsideCorner ? rect.topLeft()     : rect.topRight();
}

void CalloutBackgroundItem::resize(QPointF grabbed)
{
  if (selectedGrabber == MoveHandle::WhichMove) {
    QGraphicsPixmapItem::setPos(position + grabbed);   // the distance
    sizeChanged = true;
    placeGrabbers();
    return;
  }

  const qreal w0 = resizeBaseSize.width();
  const qreal h0 = resizeBaseSize.height();
  if (w0 < 1.0 || h0 < 1.0)
    return;

  // follow the mouse in the dominant direction, keep the aspect ratio
  const QPointF p = parentItem() ? parentItem()->mapFromScene(grabbed) : grabbed;
  resizeScale = qMax(qAbs(p.x() - resizeAnchor.x()) / w0, qAbs(p.y() - resizeAnchor.y()) / h0);
  resizeScale = qBound(16.0 / qMin(w0,h0), resizeScale, 20.0);

  const bool left = selectedGrabber == TopLeftOutsideCorner || selectedGrabber == BottomLeftOutsideCorner;
  const bool top  = selectedGrabber == TopLeftOutsideCorner || selectedGrabber == TopRightOutsideCorner;
  const QPointF topLeft = resizeAnchor - QPointF(left ? w0 * resizeScale : 0, top ? h0 * resizeScale : 0);
  setTransform(QTransform::fromScale(resizeScale,resizeScale));
  QGraphicsPixmapItem::setPos(topLeft - boundingRect().topLeft() * resizeScale);
  sizeChanged = true;
  placeGrabbers();
}

void CalloutBackgroundItem::change()
{
  if (!sizeChanged)
    return;
  sizeChanged = false;

  if (selectedGrabber == MoveHandle::WhichMove) {
    // the step group is centred together with this group, but only this one is moved
    PositionLock::dragWithoutOthers(scene(),this,[this]() { storePosition(); });
    return;
  }

  // scale of the images that makes the callout fit into the new rectangle
  const QSizeF scalable = callout->scalableSize(0.7); // texts and borders of the parts list are not scaled
  qreal scale = 1.0;
  if (scalable.width() > 0 && scalable.height() > 0)
    scale = 1.0 + qMin(resizeBaseSize.width()  * (resizeScale - 1.0) / scalable.width(),
                       resizeBaseSize.height() * (resizeScale - 1.0) / scalable.height());
  scale = qBound(0.1,scale,20.0);

  if (qAbs(scale - 1.0) < 0.01) {
    setTransform(QTransform());
    QGraphicsPixmapItem::setPos(position);
    placeGrabbers();
    return;
  }

  if (callout->joined) {
    // the step group is centred together with this group, but it keeps its position, and this one its fixed corner
    const QSizeF newSize = resizeBaseSize + scalable * (scale - 1.0);
    const bool left = selectedGrabber == TopLeftOutsideCorner || selectedGrabber == BottomLeftOutsideCorner;
    const bool top  = selectedGrabber == TopLeftOutsideCorner || selectedGrabber == TopRightOutsideCorner;
    setTransform(QTransform());
    QGraphicsPixmapItem::setPos(resizeAnchor - QPointF(left ? newSize.width() : 0, top ? newSize.height() : 0));
    PositionLock::dragWithoutOthers(scene(),this,[this,scale]() { storeSize(scale); });
  } else {
    storeSize(scale);
  }
}

/* the images are scaled, the corner opposite to the grabber stays where it is */
void CalloutBackgroundItem::storeSize(qreal scale)
{
  const QSizeF scalable = callout->scalableSize(0.7);
  const QSizeF newSize = resizeBaseSize + scalable * (scale - 1.0);
  const bool left = selectedGrabber == TopLeftOutsideCorner || selectedGrabber == BottomLeftOutsideCorner;
  const bool top  = selectedGrabber == TopLeftOutsideCorner || selectedGrabber == TopRightOutsideCorner;
  const QPointF newPos = resizeAnchor - QPointF(left ? newSize.width() : 0, top ? newSize.height() : 0);

  gui->beginMacro(QString("ResizeCallout"));

  /*
   * Keep the fixed corner. A callout next to an assembly that was never moved remains placed automatically:
   * with an offset the assembly would no longer be centred together with the callout.
   */
  PlacementData data = placement.value();
  if (data.relativeTo != CsiType || data.offsets[XX] != 0.0f || data.offsets[YY] != 0.0f ||
      callout->parentStep->csiPlacement.placement.value().locked) {
    const qreal refSize[2] = {
      data.relativeTo == CsiType ? csiRect.width()  : lpub->pageSize(callout->meta.LPub.page,0),
      data.relativeTo == CsiType ? csiRect.height() : lpub->pageSize(callout->meta.LPub.page,1) };
    // movement caused by the new size only
    Placement reference;
    reference.setSize(int(refSize[XX]),int(refSize[YY]));
    Placement resized;
    resized.placement = placement;
    int noMargin[2] = { 0, 0 };
    int oldSize[2]  = { int(resizeBaseSize.width()), int(resizeBaseSize.height()) };
    int size[2]     = { qRound(newSize.width()), qRound(newSize.height()) };
    reference.placeRelative(&resized,oldSize,noMargin);
    const QPointF oldLoc(resized.loc[XX],resized.loc[YY]);
    reference.placeRelative(&resized,size,noMargin);
    const QPointF moved = newPos - position - (QPointF(resized.loc[XX],resized.loc[YY]) - oldLoc);
    if (qAbs(moved.x()) > 1.0 || qAbs(moved.y()) > 1.0) {
      data.offsets[XX] += float(moved.x() / refSize[XX]);
      data.offsets[YY] += float(moved.y() / refSize[YY]);
      placement.setValue(data);
      storePlacement();
    }
  }

  // The submodel is processed with the settings before its line, so new lines are added at the top
  const Where topOf = callout->topOfCallout();
  QList<FloatMeta> scales { callout->meta.LPub.callout.csi.modelScale };
  if (calloutMeta.begin.value() == CalloutBeginMeta::Unassembled)
    scales << callout->meta.LPub.pli.modelScale;
  QStringList added;
  for (FloatMeta &meta : scales) {
    meta.setValue(float(qreal(meta.value()) * scale));
    const Where here = meta.here();
    const QString line = meta.format(false,false);
    if (here.modelName == topOf.modelName && here.lineNumber > topOf.lineNumber &&
        here.lineNumber < callout->bottomOfCallout().lineNumber)
      replaceMeta(here,line);
    else
      added << line;
  }
  for (const QString &line : added)
    appendMeta(topOf,line);

  gui->endMacro();
}

void CalloutBackgroundItem::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
  isHovered = !this->isSelected() && !mouseIsDown;
  placeMoveHandle(true);
  QGraphicsItem::hoverEnterEvent(event);
}

void CalloutBackgroundItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
  isHovered = false;
  placeMoveHandle(grabbersVisible);
  QGraphicsItem::hoverLeaveEvent(event);
}

void CalloutBackgroundItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
  QPen pen;
  pen.setColor(isHovered ? QColor(Preferences::sceneGuideColor) : Qt::black);
  pen.setWidth(0/*cosmetic*/);
  pen.setStyle(isHovered ? Qt::PenStyle(Preferences::sceneGuidesLine) : Qt::NoPen);
  painter->setPen(pen);
  painter->setBrush(Qt::transparent);
  painter->drawRect(this->boundingRect());
  BackgroundItem::paint(painter,option,widget);
}
