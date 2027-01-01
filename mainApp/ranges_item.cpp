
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

#include <QGraphicsItem>

#include "ranges_item.h"

#include <QRegularExpression>

#include "range.h"
#include "step.h"
#include "color.h"
#include "commonmenus.h"
#include "lpub.h"
#include "positionlock.h"
#include "joinedpages.h"
#include "csiitem.h"
#include "stepcamera.h"

/****************************************************************************
 *
 * This is the graphical representation of step groups.
 *
 * Please see lpub.h for an overall description of how the files in LPub3D
 * make up the LPub3D program.
 *
 ***************************************************************************/

MultiStepRangesBackgroundItem::MultiStepRangesBackgroundItem(
  Steps *_steps,
  QRectF rect,
  QGraphicsItem *parent,
  Meta *_meta):
    isHovered(false),
    mouseIsDown(false)
{
  meta = _meta;
  //page = dynamic_cast<Page *>(_steps);
  page = _steps;
  setRect(rect);
  setPen(Qt::NoPen);
  setBrush(Qt::NoBrush);
  setParentItem(parent);
  setToolTip(QObject::tr("Steps Group [%1 x %2 px] - right-click to modify")
             .arg(boundingRect().width())
             .arg(boundingRect().height()));
  setFlag(QGraphicsItem::ItemIsSelectable,true);
  setFlag(QGraphicsItem::ItemIsFocusable, true);
  setAcceptHoverEvents(true);
  setFlag(QGraphicsItem::ItemIsMovable,true);
  setData(ObjectId, MultiStepsBackgroundObj);
  setZValue(MULTISTEPSBACKGROUND_ZVALUE_DEFAULT);
}

void MultiStepRangesBackgroundItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
  QGraphicsItem::mousePressEvent(event);
  mouseIsDown = true;
  positionChanged = false;
  position = pos();
  if (event->button() == Qt::LeftButton)
    placeGrabbers();
}

void MultiStepRangesBackgroundItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
  QGraphicsRectItem::mouseMoveEvent(event);
  positionChanged = true;
  placeGrabbers();
}

void MultiStepRangesBackgroundItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  mouseIsDown = false;
  QGraphicsItem::mouseReleaseEvent(event);

  if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable) && positionChanged)
    storePosition();
}

/* back annotate the movement of the group into the LDraw file */
void MultiStepRangesBackgroundItem::storePosition()
{
  const QPointF newPosition = pos() - position;
  PlacementData placementData = meta->LPub.multiStep.placement.value();
  placementData.offsets[0] += newPosition.x()/page->relativeToSize[0];
  placementData.offsets[1] += newPosition.y()/page->relativeToSize[1];
  meta->LPub.multiStep.placement.setValue(placementData);

  changePlacementOffset(page->topOfSteps(),&meta->LPub.multiStep.placement,StepGroupType,true,false);
}

void MultiStepRangesBackgroundItem::placeMoveHandle(bool show)
{
  show &= bool(flags() & QGraphicsItem::ItemIsMovable);
  if (!moveHandle) {
    if (!show)
      return;
    moveHandle = new MoveHandle(this,this);
    moveHandle->setToolTip(QObject::tr("Drag to move the whole step group"));
  }
  moveHandle->setPos(rect().center().x(),rect().top());
  moveHandle->setVisible(show);
}

/* ---- resize with grabbers in the corners, the opposite corner stays fixed ---- */

static bool isLeft(int corner) { return corner == TopLeftOutsideCorner || corner == BottomLeftOutsideCorner; }
static bool isTop(int corner)  { return corner == TopLeftOutsideCorner || corner == TopRightOutsideCorner; }

static QPointF oppositeCorner(const QRectF &rect, int corner)
{
  return QPointF(isLeft(corner) ? rect.right() : rect.left(), isTop(corner) ? rect.bottom() : rect.top());
}

void MultiStepRangesBackgroundItem::placeGrabbers()
{
  if (!scene())
    return;
  bool show = isSelected();
  const QList<QGraphicsItem *> children = childItems();
  for (QGraphicsItem *child : children)
    show |= child->isSelected() && dynamic_cast<CsiItem *>(child);
  show &= bool(flags() & QGraphicsItem::ItemIsMovable);
  placeMoveHandle(show || isUnderMouse());
  if (!show && !grabbers[0])
    return;

  const int    which[4] = { TopLeftOutsideCorner, TopRightOutsideCorner, BottomRightOutsideCorner, BottomLeftOutsideCorner };
  const QRectF box      = mapRectToParent(rect());
  for (int i = 0; i < 4; i++) {
    if (!grabbers[i]) {
      grabbers[i] = new Grabber(which[i],this,parentItem());
      grabbers[i]->setToolTip(QObject::tr("Drag to resize the step group"));
      grabbers[i]->setScreenSize();
      if (!parentItem())
        scene()->addItem(grabbers[i]);
    }
    grabbers[i]->setPos(isLeft(which[i]) ? box.left() : box.right(), isTop(which[i]) ? box.top() : box.bottom());
    grabbers[i]->setVisible(show);
  }
  grabbersVisible = show;
}

QVariant MultiStepRangesBackgroundItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
  if (change == ItemSelectedHasChanged)
    placeGrabbers();
  return QGraphicsRectItem::itemChange(change,value);
}

void MultiStepRangesBackgroundItem::whichGrabber(int which)
{
  selectedGrabber = which;
  sizeChanged     = false;
  resizeScale     = 1.0;
  position        = pos();
  if (which == MoveHandle::WhichMove)
    return;
  setTransform(QTransform());
  resizeAnchor    = oppositeCorner(mapRectToParent(rect()),which);
}

void MultiStepRangesBackgroundItem::resize(QPointF grabbed)
{
  if (selectedGrabber == MoveHandle::WhichMove) {
    setPos(position + grabbed);   // the distance
    sizeChanged = true;
    placeGrabbers();
    return;
  }

  const QSizeF size = rect().size();
  if (size.width() < 1.0 || size.height() < 1.0)
    return;

  // follow the mouse in the dominant direction, keep the aspect ratio
  const QPointF p = parentItem() ? parentItem()->mapFromScene(grabbed) : grabbed;
  resizeScale = qMax(qAbs(p.x() - resizeAnchor.x()) / size.width(), qAbs(p.y() - resizeAnchor.y()) / size.height());
  resizeScale = qBound(16.0 / qMin(size.width(),size.height()), resizeScale, 20.0);

  // the steps are scaled with the group until the new images are created
  setTransform(QTransform::fromScale(resizeScale,resizeScale));
  setPos(resizeAnchor - oppositeCorner(rect(),selectedGrabber) * resizeScale);
  sizeChanged = true;
  placeGrabbers();
}

static MultiStepRangesBackgroundItem *findGroup(QGraphicsScene *scene)
{
  const QList<QGraphicsItem *> items = scene->items();
  for (QGraphicsItem *item : items)
    if (MultiStepRangesBackgroundItem *group = dynamic_cast<MultiStepRangesBackgroundItem *>(item))
      return group;
  return nullptr;
}

void MultiStepRangesBackgroundItem::change()
{
  if (!sizeChanged)
    return;
  sizeChanged = false;

  if (selectedGrabber == MoveHandle::WhichMove) {
    storePosition();
    return;
  }

  const QSizeF oldSize  = rect().size();
  const QSizeF wanted   = oldSize * resizeScale;
  const QSizeF scalable = page->scalableSize(0.0);

  // numbers, parts lists and margins keep their size, so the images change more than the group
  qreal scale = 1.0;
  if (scalable.width() > 0 && scalable.height() > 0)
    scale += qMin((wanted.width()  - oldSize.width())  / scalable.width(),
                  (wanted.height() - oldSize.height()) / scalable.height());
  scale = qBound(0.1,scale,20.0);
  if (qAbs(scale - 1.0) < 0.01) {
    setTransform(QTransform());
    setPos(position);
    placeGrabbers();
    return;
  }

  QList<float> oldScales;
  const QList<Step *> steps = StepCamera::groupSteps();
  for (Step *step : steps)
    oldScales << step->csiStepMeta.modelScale.value();

  const auto setScales = [&oldScales](qreal scale) {
    const QList<Step *> steps = StepCamera::groupSteps();
    gui->beginMacro("GroupScale");
    for (int i = qMin(steps.size(),oldScales.size()) - 1; i >= 0; i--) {
      FloatMeta meta = steps[i]->csiStepMeta.modelScale;
      meta.setValue(float(oldScales[i] * scale));
      lpub->mi.setMetaOfStep(steps[i]->topOfStep(),steps[i]->bottomOfStep(),&meta);
    }
    gui->endMacro();
  };

  // this item is deleted when the page is displayed again
  QGraphicsScene *view   = scene();
  const int       corner = selectedGrabber;
  const QPointF   anchor = parentItem() ? parentItem()->mapToScene(resizeAnchor) : resizeAnchor;

  gui->beginMacro("ResizeStepGroup");
  setScales(scale);

  QSizeF lastSize  = oldSize;
  qreal  lastScale = 1.0;
  for (int pass = 0; pass < 3; pass++) {
    Gui::displayPageInMacro();
    MultiStepRangesBackgroundItem *group = findGroup(view);
    if (!group)
      break;
    const QSizeF size = group->rect().size();
    const qreal  over = qMax(size.width() - wanted.width(), size.height() - wanted.height());
    if (qAbs(over) <= 2.0 || pass == 2)
      break;
    // the size changes linearly with the scale
    qreal next = 20.0;
    const qreal change[2] = { size.width() - lastSize.width(),   size.height() - lastSize.height() };
    const qreal todo[2]   = { wanted.width() - size.width(),     wanted.height() - size.height() };
    for (int i = 0; i < 2; i++)
      if (change[i] * (scale - lastScale) > 0)
        next = qMin(next, scale + todo[i] * (scale - lastScale) / change[i]);
    next = qBound(0.1,next,20.0);
    if (qAbs(next - scale) < 0.001)
      break;
    lastSize  = size;
    lastScale = scale;
    scale     = next;
    setScales(scale);
  }

  // the group is placed by its size and what is next to it, move the fixed corner back
  for (int pass = 0; pass < 3; pass++) {
    MultiStepRangesBackgroundItem *group = findGroup(view);
    if (!group)
      break;
    const QPointF distance = anchor - oppositeCorner(group->mapRectToScene(group->rect()),corner);
    if (qAbs(distance.x()) <= 1.0 && qAbs(distance.y()) <= 1.0)
      break;
    PositionLock::move(group,distance);
    Gui::displayPageInMacro();
  }
  gui->endMacro();
}

void MultiStepRangesBackgroundItem::autoSizeSteps(QGraphicsScene *scene)
{
  MultiStepRangesBackgroundItem *group = findGroup(scene);
  QList<Step *> steps = StepCamera::groupSteps();
  if (!group || steps.isEmpty())
    return;

  // several groups: all steps on the page
  if (JoinedPages::hasJoined(scene)) {
    JoinedPages::autoSize();
    return;
  }

  // a frame that is larger than the page is reduced to the page
  const QRectF frame = group->mapRectToScene(group->rect());
  const QSizeF pageSize(lpub->pageSize(group->meta->LPub.page,XX),lpub->pageSize(group->meta->LPub.page,YY));
  const qreal  border = 0.02 * qMin(pageSize.width(),pageSize.height());
  const QRectF pageArea = QRectF(QPointF(0,0),pageSize).adjusted(border,border,-border,-border);
  const QSizeF wanted = frame.size().boundedTo(pageArea.size());

  // a fixed size of a step does not fit to the new scale
  static const QRegularExpression stepSize("^\\s*0\\s+!?LPUB\\s+MULTI_STEP\\s+STEP_SIZE\\s+LOCAL\\b");
  QList<Where> sizeLines;
  bool sameSize = true;
  for (int i = steps.size() - 1; i >= 0; i--) {
    const Where top = steps[i]->topOfStep();
    for (int line = steps[i]->bottomOfStep().lineNumber; line >= top.lineNumber; line--)
      if (lpub->ldrawFile.readLine(top.modelName,line).contains(stepSize))
        sizeLines << Where(top.modelName,line);
    sameSize &= qAbs(steps[i]->csiStepMeta.modelScale.value() - steps[0]->csiStepMeta.modelScale.value()) < 0.00005f;
  }

  // nothing to do, do not add an empty undo step
  if (sameSize && sizeLines.isEmpty() && pageArea.adjusted(-1,-1,1,1).contains(frame))
    return;

  gui->beginMacro("AutoSizeSteps");
  for (const Where &line : sizeLines)
    gui->deleteLine(line);
  if (!sizeLines.isEmpty())
    Gui::displayPageInMacro();

  const auto sameScale = [] (float scale) {
    const QList<Step *> steps = StepCamera::groupSteps();
    bool set = false;
    // lines are added, so from the last to the first step
    for (int i = steps.size() - 1; i >= 0; i--) {
      FloatMeta meta = steps[i]->csiStepMeta.modelScale;
      if (qAbs(meta.value() - scale) < 0.00005f)
        continue;
      meta.setValue(scale);
      lpub->mi.setMetaOfStep(steps[i]->topOfStep(),steps[i]->bottomOfStep(),&meta);
      set = true;
    }
    if (set)
      Gui::displayPageInMacro();
  };
  const auto rounded = [] (qreal scale) { return qRound(qBound(0.01,scale,20.0) * 10000.0) / 10000.0; };

  // the size depends on the scale, but parts lists, numbers and margins keep their size:
  // estimate the scale from the last size, between the largest that fits and the smallest that does not
  qreal scale = 20.0, fits = 0.0, tooLarge = 0.0;
  steps = StepCamera::groupSteps();
  for (Step *step : steps)
    scale = qMin(scale,qreal(step->csiStepMeta.modelScale.value()));
  scale = rounded(scale);
  for (int pass = 0; pass < 10; pass++) {
    sameScale(float(scale));
    group = findGroup(scene);
    if (!group)
      break;
    const QSizeF size  = group->rect().size();
    const qreal  space = qMin(wanted.width() - size.width(), wanted.height() - size.height());
    if (space >= 0.0)
      fits = qMax(fits,scale);
    else
      tooLarge = tooLarge > 0.0 ? qMin(tooLarge,scale) : scale;
    if ((space >= 0.0 && space <= 3.0) || (fits > 0.0 && tooLarge > 0.0 && tooLarge / fits < 1.003))
      break;

    const QSizeF scalable = group->steps()->scalableSize(0.0);
    qreal next = scale;
    if (scalable.width() > 0.0 && scalable.height() > 0.0)
      next *= 1.0 + qMin((wanted.width()  - 1.0 - size.width())  / scalable.width(),
                         (wanted.height() - 1.0 - size.height()) / scalable.height());
    if (tooLarge > 0.0 && next >= tooLarge)
      next = (fits + tooLarge) / 2.0;
    if (next <= fits)
      next = tooLarge > 0.0 ? (fits + tooLarge) / 2.0 : fits * 1.1;
    next = rounded(next);
    if (qAbs(next - scale) < 0.00005)
      break;
    scale = next;
  }
  if (fits > 0.0)
    sameScale(float(fits));

  // in the middle of the old frame, but inside of the page
  for (int pass = 0; pass < 3; pass++) {
    group = findGroup(scene);
    if (!group)
      break;
    const QRectF now = group->mapRectToScene(group->rect());
    QRectF target = now;
    target.moveCenter(frame.center());
    target.moveLeft(qMax(pageArea.left(),qMin(target.left(),pageArea.right()  - target.width())));
    target.moveTop( qMax(pageArea.top(), qMin(target.top(), pageArea.bottom() - target.height())));
    const QPointF distance = target.topLeft() - now.topLeft();
    if (qAbs(distance.x()) <= 1.0 && qAbs(distance.y()) <= 1.0)
      break;
    PositionLock::move(group,distance);
    Gui::displayPageInMacro();
  }
  gui->endMacro();
}

void MultiStepRangesBackgroundItem::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
    isHovered = !this->isSelected() && !mouseIsDown;
    placeMoveHandle(true);
    QGraphicsItem::hoverEnterEvent(event);
}

void MultiStepRangesBackgroundItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
    isHovered = false;
    placeMoveHandle(grabbersVisible);
    QGraphicsItem::hoverLeaveEvent(event);
}

void MultiStepRangesBackgroundItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
    QPen pen;
    pen.setColor(isHovered ? QColor(Preferences::sceneGuideColor) : Qt::black);
    pen.setWidth(0/*cosmetic*/);
    pen.setStyle(isHovered ? Qt::PenStyle(Preferences::sceneGuidesLine) : Qt::NoPen);
    painter->setPen(pen);
    painter->setBrush(Qt::transparent);
    painter->drawRect(this->boundingRect());
    QGraphicsRectItem::paint(painter,option,widget);
}

MultiStepRangeBackgroundItem::MultiStepRangeBackgroundItem(
  Steps  *_steps,
  Range  *_range,
  Meta   *_meta,
  int     _offset_x,
  int     _offset_y,
  QGraphicsItem *parent)
{
  meta = _meta;
  page = _steps;

  MultiStepMeta *multiStep = &_meta->LPub.multiStep;
  background        = nullptr;
  border            = nullptr;
  margin            = &multiStep->margin;
  placement         = &multiStep->placement;
  freeform          = &multiStep->freeform;
  alloc             = &multiStep->alloc;
  subModelFont      = &multiStep->subModelFont;
  subModelFontColor = &multiStep->subModelFontColor;
  perStep           = &multiStep->pli.perStep;
  relativeType      = _steps->relativeType;
  int tx = _offset_x+_range->loc[XX];
  int ty = _offset_y+_range->loc[YY];
  setRect(tx,ty, _steps->size[XX], _steps->size[YY]);

  setPen(QPen(Qt::NoPen));
  setBrush(QBrush(Qt::NoBrush));
  setToolTip(QObject::tr("Step Group [%1 x %2 px] - right-click to modify")
             .arg(boundingRect().width())
             .arg(boundingRect().height()));
  setParentItem(parent);
  setData(ObjectId, MultiStepBackgroundObj);
  setZValue(MULTISTEPBACKGROUND_ZVALUE_DEFAULT);
}

void MultiStepRangeBackgroundItem::contextMenuEvent(
  QGraphicsSceneContextMenuEvent *event)
{
  QMenu menu;
  QString name = QObject::tr("Step Group");

  QAction *placementAction    = lpub->getAct("placementAction.1");
  PlacementData placementData = meta->LPub.multiStep.placement.value();
  placementAction->setWhatsThis(commonMenus.naturalLanguagePlacementWhatsThis(StepGroupType,placementData,name));
  commonMenus.addAction(placementAction,menu,name);

  QAction *perStepAction      = nullptr;
  if (meta->LPub.multiStep.pli.perStep.value()) {
    perStepAction = lpub->getAct("noPartsListAction.1");
  } else {
    perStepAction = lpub->getAct("partsListAction.1");
  }
  commonMenus.addAction(perStepAction,menu,QObject::tr("Step"));

  QAction *allocAction        = nullptr;
  if (page->allocType() == Vertical) {
    allocAction               = lpub->getAct("displayRowsAction.1");
  } else {
    allocAction               = lpub->getAct("displayColumnsAction.1");
  }
  commonMenus.addAction(allocAction,menu,name);

  QAction *marginAction       = lpub->getAct("marginAction.1");
  commonMenus.addAction(marginAction,menu,name);

  QAction *autoSizeAction     = menu.addAction(QIcon(":/resources/scale.png"),QObject::tr("Auto-Size Steps"));
  autoSizeAction->setStatusTip(JoinedPages::hasJoined(scene())
    ? QObject::tr("Show all steps on this page in the same scale, as large as possible")
    : QObject::tr("Show all steps in the same scale, as large as possible in the frame of the step group"));

  PositionLock::addToMenu(menu,parentItem());

  QAction *selectedAction     = menu.exec(event->screenPos());

  if ( ! selectedAction || PositionLock::trigger(selectedAction)) {
      return;
  }

  if (selectedAction == autoSizeAction) {
    MultiStepRangesBackgroundItem::autoSizeSteps(scene());
    return; // this item is deleted
  }

  if (selectedAction == placementAction) {
    changePlacement(PageType,
                    relativeType,
                    QObject::tr("%1 Placement"),
                    page->topOfSteps(),
                    page->bottomOfSteps(),
                    &meta->LPub.multiStep.placement,
                    true,1,false);
  } else if (selectedAction == perStepAction) {
    changeBool(page->topOfSteps(),
               page->bottomOfSteps(),
              &meta->LPub.multiStep.pli.perStep,true,1,false,false);
  } else if (selectedAction == marginAction) {
    changeMargins(QObject::tr("%1 Margins"),
                  page->topOfSteps(),
                  page->bottomOfSteps(),
                  margin);
  } else if (selectedAction == allocAction) {
    changeAlloc(page->topOfSteps(),
                page->bottomOfSteps(),
                page->allocMeta());
  }
}

/******************************************************************************
 * Divider pointer item routines
 *****************************************************************************/

#include "dividerpointeritem.h"

DividerItem::DividerItem(
  Step       *_step,
  Meta       *_meta,
  int         _offsetX,
  int         _offsetY):
    isHovered(false),
    mouseIsDown(false)
{
  meta               = *_meta;
  parentStep         =  _step;
  Range  *range      =  _step->range();
  Steps  *steps      =  _step->grandparent();
  parentRelativeType =  steps->relativeType;
  placement          =  steps->placement;
  SepData sepData    =  range->sepMeta.valuePixels();

  AllocEnc allocEnc;
  if (parentRelativeType == CalloutType) {
    allocEnc = meta.LPub.callout.alloc.value();
  } else {
    allocEnc = meta.LPub.multiStep.alloc.value();
  }

  /* Size the divider length */

  int separatorLength, separatorWidthX, separatorHeightY, spacingWidthX, spacingHeightY;
  if(parentStep->dividerType == StepDivider) {// Step divider
    if (sepData.type != SepData::Default)
      separatorLength = int(sepData.length);
    else
      separatorLength = allocEnc == Vertical ? range->size[XX] : range->size[YY];
  } else {                                    // Range divider
    separatorLength = allocEnc == Vertical ? range->size[YY] : range->size[XX];
  }

  /* Size the rectangle around the divider */

//#ifdef QT_DEBUG_MODE
//  QString dividerType = QString("%1").arg(parentStep->dividerType == StepDivider ? "Step" : "Range");
//          logDebug() << "\n" << dividerType << " Divider Attributes for Step [" << _step->stepNumber.number << "]:"
//                     << "\nseparatorLength    [" << separatorLength << "]"
//                     << "\nallocEnc           [" << (allocEnc == Vertical ? "Vertical" : "Horizontal") << "]"
//                     << "\nsepData.margin[XX] [" << sepData.margin[XX] << "]"
//                     << "\nsepData.margin[YY] [" << sepData.margin[YY] << "]"
//                     << "\nsepData.thickness  [" << sepData.thickness << "]"
//                     << "\nrange->stepSpacing [" << range->stepSpacing << "]"
//                     << "\nseparatorHeightX   [" << sepData.margin[XX]+sepData.thickness*2 << "]  sepData.margin[XX] + sepData.thickness * 2"
//                     << "\nseparatorHeightY   [" << sepData.margin[YY]+sepData.thickness*2 << "]  sepData.margin[YY] + sepData.thickness * 2"
//                     << "\nseparatorWidthX V  [" << sepData.margin[XX]+sepData.thickness/2 << "] sepData.margin[XX] + sepData.thickness / 2"
//                     << "\nseparatorWidthY H  [" << sepData.margin[YY]+sepData.thickness/2 << "] sepData.margin[YY] + sepData.thickness / 2"
//                     << "\nspacingHeightY  V  [" << (sepData.margin[YY]+sepData.thickness+range->stepSpacing)/2 << "] (sepData.margin[YY]+sepData.thickness+range->stepSpacing) / 2"
//                     << "\nspacingHeightX  H  [" << (sepData.margin[XX]+sepData.thickness+range->stepSpacing)/2 << "] (sepData.margin[XX]+sepData.thickness+range->stepSpacing) / 2"
//                        ;
//#endif

  if(parentStep->dividerType == StepDivider) { // Step divider
      separatorHeightY = int(sepData.margin[YY]+sepData.thickness)*2;
      separatorWidthX  = int(sepData.margin[XX]+sepData.thickness)*2;
      if (allocEnc == Vertical) {
          if (sepData.type == SepData::LenPage) // Manually adjust page size
              separatorLength = lpub->pageSize(meta.LPub.page,XX) - (_offsetX + separatorWidthX);
          setRect(_offsetX,
                  _offsetY,
                  separatorLength,
                  separatorHeightY);
//#ifdef QT_DEBUG_MODE
//          logDebug() << "\nStep Divider Vertical Rectangle for Step [" << _step->stepNumber.number << "]:"
//                     << "\nrectangle::(x1) [" << _offsetX << "] offsetX"
//                     << "\nrectangle::(y1) [" << _offsetY << "] offsetY"
//                     << "\nrectangle::(x2) [" << separatorLength << "] separatorLength"
//                     << "\nrectangle::(y2) [" << separatorHeightY << "] separatorHeightY"
//                        ;
//#endif
      } else {
          if (sepData.type == SepData::LenPage) // // Manually adjust page size
              separatorLength = lpub->pageSize(meta.LPub.page,YY) - (_offsetY + separatorHeightY);
          setRect(_offsetX,
                  _offsetY,
                  separatorWidthX,
                  separatorLength);
//#ifdef QT_DEBUG_MODE
//          logDebug() << "\nStep Divider Horizontal Rectangle for Step [" << _step->stepNumber.number << "]:"
//                     << "\nrectangle::(x1) [" << _offsetX << "] offsetX"
//                     << "\nrectangle::(y1) [" << _offsetY << "] offsetY"
//                     << "\nrectangle::(x2) [" << separatorWidthX << "] separatorWidthX"
//                     << "\nrectangle::(y2) [" << separatorLength << "] separatorLength"
//                        ;
// #endif
      }
  } else {                        // Range divider
      separatorHeightY = int(sepData.margin[YY])+int(sepData.thickness)*2;
      separatorWidthX  = int(sepData.margin[XX])+int(sepData.thickness)*2;
      if (allocEnc == Vertical) {
        setRect(_offsetX,
                _offsetY,
                separatorWidthX,
                separatorLength);
//#ifdef QT_DEBUG_MODE
//        logDebug() << "\nRange Divider Horizontal Rectangle for Step [" << _step->stepNumber.number << "]:"
//                   << "\nrectangle::(x1) [" << _offsetX << "] offsetX"
//                   << "\nrectangle::(y1) [" << _offsetY << "] offsetY"
//                   << "\nrectangle::(x2) [" << separatorWidthX << "] separatorWidthX"
//                   << "\nrectangle::(y2) [" << separatorLength << "] separatorLength"
//                      ;
//#endif
      } else {
        setRect(_offsetX,
                _offsetY,
                separatorLength,
                separatorHeightY);
//#ifdef QT_DEBUG_MODE
//        logDebug() << "\nRange Divider Vertical Rectangle for Step [" << _step->stepNumber.number << "]:"
//                   << "\nrectangle::(x1) [" << _offsetX << "] offsetX"
//                   << "\nrectangle::(y1) [" << _offsetY << "] offsetY"
//                   << "\nrectangle::(x2) [" << separatorLength << "] separatorLength"
//                   << "\nrectangle::(y2) [" << separatorHeightY << "] separatorHeightY"
//                      ;
//#endif
      }
  }

  setPen(QPen(Qt::NoPen));
  setBrush(QBrush(Qt::NoBrush));
  setToolTip(QString("Divider [%1 x %2 px] - right-click to modify")
             .arg(boundingRect().width())
             .arg(boundingRect().height()));

  lineItem = new DividerLine(this);
  lineItem->stepNumber = parentStep->stepNumber.number;
  lineItem->top = parentStep->topOfStep();
  lineItem->bottom = parentStep->bottomOfStep();

  BorderData borderData;

  if (steps->relativeType == CalloutType) {
    borderData = _meta->LPub.callout.border.valuePixels();
  } else {
    borderData.margin[0] = 0;
    borderData.margin[1] = 0;
    borderData.thickness = 0;
  }

  if (double(sepData.thickness) > 0.5) {
    // determine the position of the divider
    if(parentStep->dividerType == StepDivider) {     // Step divider
        if (allocEnc == Vertical) {
            separatorWidthX = int(sepData.margin[XX])+int(sepData.thickness)/2;
            spacingHeightY  = int(sepData.margin[YY])+int(sepData.thickness+range->stepSpacing)/2;
            lineItem->setLine(_offsetX-separatorWidthX,
                              _offsetY-spacingHeightY,    // top
                              _offsetX+separatorLength+separatorWidthX,
                              _offsetY-spacingHeightY);   // top
//#ifdef QT_DEBUG_MODE
//            logDebug() << "\nStep Divider Line Vertical Position points for Step [" << _step->stepNumber.number << "]:"
//                       << "\nlineItem::(x1) [" << _offsetX-separatorWidthX << "] offsetX - separatorWidthX"
//                       << "\nlineItem::(y1) [" << _offsetY-spacingHeightY << "] offsetY - spacingHeightY"
//                       << "\nlineItem::(x2) [" << _offsetX+separatorLength-separatorWidthX << "] offsetX + separatorLength - separatorWidthX"
//                       << "\nlineItem::(y2) [" << _offsetY-spacingHeightY << "] offsetY - (sepData.margin[YY] + spacingHeightY"
//                          ;
//#endif
        } else {
            separatorHeightY = int(sepData.margin[YY])+int(sepData.thickness)/2;
            spacingWidthX    = /*sepData.margin[XX]+*/int(sepData.thickness+range->stepSpacing)/2;
            lineItem->setLine(_offsetX-spacingWidthX,     // left
                              _offsetY-separatorHeightY,
                              _offsetX-spacingWidthX,     // left
                              _offsetY+separatorLength-separatorHeightY);
//#ifdef QT_DEBUG_MODE
//            logDebug() << "\nStep Divider Line Horizontal Position points for Step [" << _step->stepNumber.number << "]:"
//                       << "\nlineItem::(x1) [" << _offsetX-spacingWidthX << "] offsetX - spacingWidthX"
//                       << "\nlineItem::(y1) [" << _offsetY-separatorHeightY << "] offsetY - separatorHeightY"
//                       << "\nlineItem::(x2) [" << _offsetX-spacingWidthX << "] offsetX - spacingWidthX"
//                       << "\nlineItem::(y2) [" << _offsetY+separatorLength-separatorHeightY << "] offsetY + separatorLength - separatorHeightY"
//                          ;
//#endif
        }
    } else {                            // Range divider
        if (allocEnc == Vertical) {
          separatorWidthX = int(sepData.margin[XX])+int(sepData.thickness)/2;
          spacingHeightY =  0.0; //= (sepData.margin[YY]+sepData.thickness+range->stepSpacing)/2;
          lineItem->setLine(_offsetX+separatorWidthX,   // right
                            _offsetY-spacingHeightY,
                            _offsetX+separatorWidthX,   // right
                            _offsetY+separatorLength-spacingHeightY);
//#ifdef QT_DEBUG_MODE
//          logDebug() << "\nRange Divider Line Vertical Position points for Step [" << _step->stepNumber.number << "]:"
//                     << "\nlineItem::(x1) [" << _offsetX+separatorWidthX << "] offsetX + separatorWidth"
//                     << "\nlineItem::(y1) [" << _offsetY << "] offsetY"
//                     << "\nlineItem::(x2) [" << _offsetX+separatorWidthX << "] offsetX + separatorWidth"
//                     << "\nlineItem::(y2) [" << _offsetY+separatorLength << "] offsetY + separatorLength"
//                        ;
//#endif
        } else {
          separatorHeightY = int(sepData.margin[YY])+int(sepData.thickness)/2;
          spacingWidthX    = 0.0; //(sepData.margin[XX]+sepData.thickness+range->stepSpacing)/2;
          lineItem->setLine(_offsetX-spacingWidthX,
                            _offsetY+separatorHeightY,   // top
                            _offsetX+separatorLength-spacingWidthX,
                            _offsetY+separatorHeightY);  // top
//#ifdef QT_DEBUG_MODE
//          logDebug() << "\nRange Divider Line Horizontal Position points for Step [" << _step->stepNumber.number << "]:"
//                     << "\nlineItem::(x1) [" << _offsetX-spacingWidthX << "] offsetX - spacingWidthX"
//                     << "\nlineItem::(y1) [" << _offsetY+separatorHeightY << "] offsetY + separatorHeightY"
//                     << "\nlineItem::(x2) [" << _offsetX+separatorLength-spacingWidthX << "] offsetX + separatorLength - spacingWidthX"
//                     << "\nlineItem::(y2) [" << _offsetY+separatorHeightY << "] offsetY + separatorHeightY"
//                        ;
//#endif
        }
    }

    loc[XX]  = int(lineItem->boundingRect().x());
    loc[YY]  = int(lineItem->boundingRect().y());
    size[XX] = int(lineItem->boundingRect().size().width());
    size[YY] = int(lineItem->boundingRect().size().height());

//#ifdef QT_DEBUG_MODE
//    logDebug() << "\nFinal " << dividerType << " Divider Dimensions for Step [" << _step->stepNumber.number << "]:"
//               << "\nlineItem::loc XX  [" << loc[XX] << "]"
//               << "\nlineItem::loc YY  [" << loc[YY] << "]"
//               << "\nlineItem::size XX [" << size[XX] << "]"
//               << "\nlineItem::size YY [" << size[YY] << "]"
//               << "\nlineItem::size    [" << lineItem->boundingRect().size() << "]"
//                  ;
//#endif

    QPen pen(LDrawColor::color(sepData.color));
    pen.setWidth(int(sepData.thickness));
    pen.setCapStyle(Qt::RoundCap);
    lineItem->setPen(pen);
  }

  setData(ObjectId, DividerObj);
  setZValue(DIVIDER_ZVALUE_DEFAULT);

  setFlag(QGraphicsItem::ItemIsSelectable,true);
  setFlag(QGraphicsItem::ItemIsFocusable, true);
  setAcceptHoverEvents(true);
}

DividerItem::~DividerItem()
{
  graphicsDividerPointerList.clear();
}

void DividerItem::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
  QMenu menu;
  const QString name = QObject::tr("Divider");

  QAction *editDividerAction   = lpub->getAct("editDividerAction.1");
  commonMenus.addAction(editDividerAction,menu);

  QAction *deleteDividerAction = lpub->getAct("deleteDividerAction.1");
  commonMenus.addAction(deleteDividerAction,menu,name);

  QAction *selectedAction      = menu.exec(event->screenPos());

  if (selectedAction == nullptr) {
    return;
  }

  Step *nextStep = nullptr;
  nextStep = parentStep->nextStep();
  if ( ! nextStep)
      return;
  Where topOfStep    = nextStep->topOfStep();
  Where bottomOfStep = nextStep->bottomOfStep();
  Range *range       = parentStep->range();

  if (selectedAction == editDividerAction) {

    changeDivider(name,topOfStep,bottomOfStep,&range->sepMeta,1,false);

  } else if (selectedAction == deleteDividerAction) {

    enum Type { Attribute, MetaCmd };

    Where undefined;
    QString modelName;
    QList<int> lineNumbers;
    QHash<int, Type> hash;

    beginMacro("deleteDividerMetas");

    // first we delete any divider pointers
    bool stepList = parentStep->dividerType == StepDivider;
    int listSize  = stepList ? range->stepDividerPointerList.size() :
                               range->rangeDividerPointerList.size();
    // capture list of pointers and their attirbutes if any
    for (int j = 0; j < listSize; j++) {
      Pointer *pointer        = stepList ? range->stepDividerPointerList[j] :
                                           range->rangeDividerPointerList[j];
      if (pointer->stepNum   == parentStep->stepNumber.number) {
        modelName             = pointer->here.modelName;
        PointerAttribData pad = pointer->pointerAttrib.value();
        // for each pointer load the pointer...
        hash.insert(pointer->here.lineNumber,MetaCmd);
        lineNumbers << pointer->here.lineNumber;
        // load pointer attributes if any..
        Where lineAttribTop = Where(pad.lineHere.modelName,pad.lineHere.lineNumber);
        if (lineAttribTop != undefined) {
            hash.insert(lineAttribTop.lineNumber,Attribute);
            lineNumbers << lineAttribTop.lineNumber;
        }
        Where borderAttribTop = Where(pad.borderHere.modelName,pad.borderHere.lineNumber);
        if (borderAttribTop != undefined) {
            hash.insert(borderAttribTop.lineNumber,Attribute);
            lineNumbers << borderAttribTop.lineNumber;
        }
        Where tipAttribTop = Where(pad.tipHere.modelName,pad.tipHere.lineNumber);
        if (tipAttribTop != undefined) {
            hash.insert(tipAttribTop.lineNumber,Attribute);
            lineNumbers << tipAttribTop.lineNumber;
        }
      }
    }
    // sort the line numbers...
    lpub_sort(lineNumbers.begin(),lineNumbers.end());
    // process from last to first to preserve line numbers
    int lastLineNumber = -1;
    for (int k = lineNumbers.size() - 1; k >= 0; --k) {
      int lineNumber  = lineNumbers[k];
      if (lineNumber != lastLineNumber) {
        Where here(modelName,lineNumber);
        QHash<int, Type>::iterator i = hash.find(lineNumber);
        while (i != hash.end() && i.key() == lineNumber) {
          if (i.value() == Attribute)
            deletePointerAttribute(here,true);
          else
            deleteMeta(here);
          ++i;
        }
        lastLineNumber = lineNumber;
      }
    }
    // delete divider
    deleteDivider(parentRelativeType,parentStep->topOfStep());
    endMacro();
  }
}

void DividerItem::addGraphicsPointerItem(Pointer *pointer, QGraphicsView *view)
{
    // This is the background for the dividerPointer line.
    QRect dividerRect(loc[XX],loc[YY],size[XX],size[YY]);
    background = new DividerBackgroundItem(
                &meta,
                dividerRect,
                parentItem());
    background->stepNumber = parentStep->stepNumber.number;
    background->top        = parentStep->topOfStep();
    background->bottom     = parentStep->bottomOfStep();
    background->setPos(loc[XX],loc[YY]);
    background->setFlag(QGraphicsItem::ItemIsMovable, false);
    background->setFlag(QGraphicsItem::ItemIsSelectable, false);

    DividerPointerItem *pi =
            new DividerPointerItem(
                this,
                pointer,
                background,
                view);
    graphicsDividerPointerList.append(pi);
}

void DividerItem::updatePointers(QPoint &delta)
{
  for (int i = 0; i < graphicsDividerPointerList.size(); i++) {
    DividerPointerItem *pointerItem = graphicsDividerPointerList[i];
    pointerItem->updatePointer(delta);
  }
}

void DividerItem::drawTips(QPoint &delta, int type)
{
  for (int i = 0; i < graphicsDividerPointerList.size(); i++) {
    DividerPointerItem *pointerItem = graphicsDividerPointerList[i];
    int initiator = type ? type : 102 /*DividerType*/;
    pointerItem->drawTip(delta,initiator);
  }
}

void DividerItem::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
    isHovered = !this->isSelected() && !mouseIsDown;
    QGraphicsItem::hoverEnterEvent(event);
}

void DividerItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
    isHovered = false;
    QGraphicsItem::hoverLeaveEvent(event);
}

void DividerItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    mouseIsDown = true;
    QGraphicsItem::mousePressEvent(event);
    update();
}

void DividerItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    mouseIsDown = false;
    QGraphicsItem::mouseReleaseEvent(event);
    update();
}

void DividerItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
    QPen pen;
    pen.setColor(isHovered ? QColor(Preferences::sceneGuideColor) : Qt::black);
    pen.setWidth(0/*cosmetic*/);
    pen.setStyle(isHovered ? Qt::PenStyle(Preferences::sceneGuidesLine) : Qt::NoPen);
    painter->setPen(pen);
    painter->setBrush(Qt::transparent);
    painter->drawRect(this->boundingRect());
    QGraphicsRectItem::paint(painter,option,widget);
}

/******************************************************************************
 * Divider line routines
 *****************************************************************************/

DividerLine::DividerLine(DividerItem *parent)
{
  setParentItem(parent);
  setData(ObjectId, DividerLineObj);
  setZValue(DIVIDERLINE_ZVALUE_DEFAULT);
}

void DividerLine::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
  DividerItem *dividerItem = dynamic_cast<DividerItem *>(parentItem());
  dividerItem->contextMenuEvent(event);
}

/******************************************************************************
 * Divider background item routine
 *****************************************************************************/

DividerBackgroundItem::DividerBackgroundItem(
  Meta          *_meta,
  QRect         &_dividerRect,
  QGraphicsItem *parent)
    :QGraphicsRectItem(parent)
{
  border = &_meta->LPub.pointerBase.border;

  setRect(0,0,_dividerRect.width(),_dividerRect.height());
  setToolTip(QString());
  setPen(QPen(Qt::NoPen));
  setBrush(QBrush(Qt::NoBrush));
  setParentItem(parent);
  setData(ObjectId, DividerBackgroundObj);
  setZValue(DIVIDERBACKGROUND_ZVALUE_DEFAULT);
}
