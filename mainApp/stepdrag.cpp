/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "stepdrag.h"

#include <QAction>
#include <QApplication>
#include <QMenu>

#include "callout.h"
#include "calloutbackgrounditem.h"
#include "csiitem.h"
#include "lpub.h"
#include "numberitem.h"
#include "pli.h"
#include "range.h"
#include "rotateiconitem.h"
#include "step.h"
#include "submodelitem.h"

namespace
{

const char ResetProperty[] = "resetStepPosition";

QSizeF pageSize()
{
    return QSizeF(lpub->pageSize(lpub->page.meta.LPub.page, XX), lpub->pageSize(lpub->page.meta.LPub.page, YY));
}

/* callouts that are placed on the page do not move with the step */
bool isPlacedOnPage(Callout *callout)
{
    const PlacementType relativeTo = callout->placement.value().relativeTo;
    return relativeTo == PageType || relativeTo == StepGroupType;
}

bool belongsTo(QGraphicsItem *item, Step *step)
{
    if (CsiItem *csi = dynamic_cast<CsiItem *>(item))
        return csi->step == step;
    if (PliBackgroundItem *pli = dynamic_cast<PliBackgroundItem *>(item))
        return pli->pli && pli->pli == &step->pli;
    if (StepNumberItem *number = dynamic_cast<StepNumberItem *>(item))
        return number->step == step;
    if (RotateIconItem *icon = dynamic_cast<RotateIconItem *>(item))
        return icon->step == step;
    if (SubModelBackgroundItem *model = dynamic_cast<SubModelBackgroundItem *>(item))
        return model->subModel && model->subModel == &step->subModel;
    if (item == step->stepBackground)
        return true;
    for (Callout *callout : step->list)
        if (!isPlacedOnPage(callout) && (item == callout->background || item == callout->underpinnings))
            return true;
    return false;
}

} // namespace

bool StepDrag::isMovable(Step *step)
{
    if (!step || !step->calledOut)
        return step && step->multiStep;
    Callout *callout = step->callout();
    return callout && callout->joined;
}

QPoint StepDrag::offset(Step *step)
{
    const QSizeF size = pageSize();
    return QPoint(qRound(step->stepOffset.value(XX) * size.width()), qRound(step->stepOffset.value(YY) * size.height()));
}

void StepDrag::store(Step *step, const QPointF &offset)
{
    FloatPairMeta meta = step->stepOffset;
    const QSizeF size = pageSize();
    if (offset.isNull()) {
        const Where here = meta.here(), top = step->topOfStep(), bottom = step->bottomOfStep();
        if (here.modelName == top.modelName && here.lineNumber >= top.lineNumber && here.lineNumber <= bottom.lineNumber)
            lpub->mi.deleteMeta(here);
        return;
    }
    meta.setValues(float(offset.x() / size.width()), float(offset.y() / size.height()));
    lpub->mi.setMetaOfStep(step->topOfStep(), step->bottomOfStep(), &meta);
}

void StepDrag::begin(CsiItem *item)
{
    mStep = nullptr;
    mMoved = false;
    mItems.clear();
    if (!isMovable(item->step) || item->step->csiPlacement.placement.value().locked)
        return;
    mStep = item->step;
    const QList<QGraphicsItem *> items = item->parentItem() ? item->parentItem()->childItems() : item->scene()->items();
    for (QGraphicsItem *other : items)
        if (belongsTo(other, mStep))
            mItems.append(qMakePair(other, other->pos()));
}

bool StepDrag::move(const QPointF &distance, int screenDistance)
{
    if (!mStep || (!mMoved && screenDistance < QApplication::startDragDistance()))
        return false;
    mMoved = true;
    mDistance = distance;
    for (const QPair<QGraphicsItem *, QPointF> &item : mItems)
        item.first->setPos(item.second + distance);
    return true;
}

bool StepDrag::end()
{
    Step *step = mStep;
    mStep = nullptr;
    mItems.clear();
    if (!step || !mMoved)
        return false;
    mMoved = false;
    gui->beginMacro("MoveStep");
    // the tips of the callouts that stay in place point to the assembly
    QPoint distance = mDistance.toPoint();
    for (Callout *callout : step->list)
        if (isPlacedOnPage(callout))
            callout->updatePointers(distance);
    store(step, offset(step) + mDistance);
    gui->endMacro();
    return true;
}

void StepDrag::addToMenu(QMenu &menu, CsiItem *item)
{
    if (!isMovable(item->step) || offset(item->step).isNull())
        return;
    QAction *action = menu.addAction(QObject::tr("Reset Step Position"));
    action->setStatusTip(QObject::tr("Move this step back to its normal place in the step group"));
    action->setProperty(ResetProperty, true);
}

bool StepDrag::trigger(QAction *action, CsiItem *item)
{
    if (!action || !action->property(ResetProperty).toBool())
        return false;
    gui->beginMacro("ResetStepPosition");
    store(item->step, QPointF());
    gui->endMacro();
    return true;
}
