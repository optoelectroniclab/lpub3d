/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "positionlock.h"

#include <QAction>
#include <QGraphicsScene>
#include <QMenu>
#include <algorithm>

#include "callout.h"
#include "calloutbackgrounditem.h"
#include "csiitem.h"
#include "lpub.h"
#include "numberitem.h"
#include "pli.h"
#include "ranges_item.h"
#include "rotateiconitem.h"
#include "step.h"
#include "submodelitem.h"

namespace
{

const char LockProperty[] = "positionLock";

enum LockAction { LockItem = 1, UnlockItem, LockAll, UnlockAll };

struct Target
{
    PlacementMeta placement;
    Where         top, bottom;  // lines of the step, step group or callout
    bool          callout = false;
    QPointF       position;     // on the page, pixels
};

QGraphicsScene *menuScene = nullptr;
QGraphicsItem  *menuItem  = nullptr;

QSizeF pageSize()
{
    return QSizeF(lpub->pageSize(lpub->page.meta.LPub.page, 0), lpub->pageSize(lpub->page.meta.LPub.page, 1));
}

QPoint lockedPosition(const PlacementData &data)
{
    const QSizeF size = pageSize();
    return QPoint(qRound(data.lockedAt[0] * size.width()), qRound(data.lockedAt[1] * size.height()));
}

/* returns false if the item can not be locked, e.g. because it is part of a callout */
bool findTarget(QGraphicsItem *item, Target &target)
{
    Step *step = nullptr;
    target.position = item->scenePos();

    if (CsiItem *csi = dynamic_cast<CsiItem *>(item)) {
        if (csi->parentRelativeType == CalloutType)
            return false;
        step = csi->step;
        target.placement = step->csiPlacement.placement;
    } else if (PliBackgroundItem *background = dynamic_cast<PliBackgroundItem *>(item)) {
        if (!background->pli || background->pli->bom || background->parentRelativeType == CalloutType)
            return false;
        // the item can have the placement of another step
        step = background->pli->step;
        if (step)
            target.placement = step->pli.placement;
    } else if (SubModelBackgroundItem *background = dynamic_cast<SubModelBackgroundItem *>(item)) {
        if (!background->subModel || background->parentRelativeType == CalloutType)
            return false;
        step = background->subModel->step;
        if (step)
            target.placement = step->subModel.placement;
    } else if (StepNumberItem *number = dynamic_cast<StepNumberItem *>(item)) {
        if (number->parentRelativeType == CalloutType)
            return false;
        step = number->step;
        if (step)
            target.placement = step->stepNumber.placement;
    } else if (RotateIconItem *icon = dynamic_cast<RotateIconItem *>(item)) {
        if (icon->parentRelativeType == CalloutType)
            return false;
        step = icon->step;
        if (step)
            target.placement = step->rotateIcon.placement;
    } else if (CalloutBackgroundItem *background = dynamic_cast<CalloutBackgroundItem *>(item)) {
        Callout *callout = background->callout;
        if (callout->parentRelativeType == CalloutType)
            return false;
        target.placement = callout->placement;
        target.top       = callout->topOfCallout();
        target.bottom    = callout->bottomOfCallout();
        target.callout   = true;
        return true;
    } else if (MultiStepRangesBackgroundItem *group = dynamic_cast<MultiStepRangesBackgroundItem *>(item)) {
        target.placement = group->steps()->placement;
        target.top       = group->steps()->topOfSteps();
        target.bottom    = group->steps()->bottomOfSteps();
        target.position += group->rect().topLeft();
        return true;
    }

    if (!step)
        return false;
    target.top    = step->topOfStep();
    target.bottom = step->bottomOfStep();
    return true;
}

bool isInside(const Where &here, const Target &target)
{
    return here.modelName == target.top.modelName &&
           here.lineNumber >= target.top.lineNumber && here.lineNumber <= target.bottom.lineNumber;
}

/* the line that is changed, or after which a line is added */
int editedLine(Target &target)
{
    const Where &here = target.placement.here();
    return isInside(here, target) ? here.lineNumber : target.top.lineNumber;
}

void lock(Target &target)
{
    MetaItem mi;
    const QSizeF  size = pageSize();
    PlacementData data = target.placement.value();
    data.locked      = true;
    data.lockedAt[0] = float(target.position.x() / size.width());
    data.lockedAt[1] = float(target.position.y() / size.height());
    target.placement.setValue(data);

    const Where here = target.placement.here();
    const bool  inside = isInside(here, target);
    if (target.callout) {
        // a callout has its own settings, they end with the callout
        if (inside)
            mi.replaceMeta(here, target.placement.format(false, false));
        else
            mi.insertMeta(target.bottom, target.placement.format(false, false));
    } else if (inside && target.placement.pushed) {
        mi.replaceMeta(here, target.placement.format(true, false));
    } else if (inside) {
        // the existing line is also for the following steps, only this step is locked
        mi.appendMeta(here, target.placement.format(true, false));
    } else {
        mi.setMetaTopOf(target.top, target.bottom, &target.placement, 1, true, false);
    }
}

void unlock(Target &target)
{
    const Where here = target.placement.here();
    if (!isInside(here, target))
        return;
    MetaItem mi;
    PlacementData data = target.placement.value();
    data.locked = false;
    target.placement.setValue(data);
    if (!target.callout && target.placement.isLocalRedundant())
        mi.deleteMeta(here);
    else
        mi.replaceMeta(here, target.placement.format(target.placement.pushed, false));
}

QList<Target> findTargets(const QList<QGraphicsItem *> &items, bool locked)
{
    QList<Target> targets;
    for (QGraphicsItem *item : items) {
        Target target;
        if (findTarget(item, target) && target.placement.value().locked == locked)
            targets << target;
    }
    // added lines must not move the lines of the following targets
    std::sort(targets.begin(), targets.end(), [](Target a, Target b) { return editedLine(a) > editedLine(b); });
    return targets;
}

QAction *addAction(QMenu &menu, const QString &text, const QString &tip, LockAction type)
{
    QAction *action = menu.addAction(text);
    action->setStatusTip(tip);
    action->setProperty(LockProperty, int(type));
    return action;
}

} // namespace

void PositionLock::apply(Placement *placement, int x, int y)
{
    const PlacementData &data = placement->placement.value();
    if (data.locked) {
        const QPoint position = lockedPosition(data);
        placement->loc[XX] = position.x() - x;
        placement->loc[YY] = position.y() - y;
    }
}

void PositionLock::apply(Step *step, Placement *csi, int x, int y)
{
    struct Item
    {
        Placement *placement;
        QPoint     origin;
    };
    const QPoint origin(x, y);
    QList<Item> items { { csi, origin }, { &step->pli, origin }, { &step->subModel, origin },
                        { &step->stepNumber, origin }, { &step->rotateIcon, origin } };
    for (Callout *callout : step->list) {
        const PlacementType relativeTo = callout->placement.value().relativeTo;
        const bool onPage = relativeTo == PageType || relativeTo == StepGroupType || relativeTo == CalloutType;
        items.append({ callout, onPage ? QPoint() : QPoint(callout->shared ? 0 : x, y) });
    }

    // how far an object moves because it, or the object next to it, is locked
    const auto shift = [&items](int index) {
        for (int depth = 0; depth < items.size(); depth++) {
            const Placement     *placement = items[index].placement;
            const PlacementData &data      = items[index].placement->placement.value();
            if (data.locked)
                return lockedPosition(data) - items[index].origin - QPoint(placement->loc[XX], placement->loc[YY]);
            int parent = 0;
            while (parent < items.size() && items[parent].placement->relativeType != data.relativeTo)
                parent++;
            if (parent == items.size() || parent == index)
                break;
            index = parent;
        }
        return QPoint();
    };

    QList<QPoint> shifts;
    for (int i = 0; i < items.size(); i++)
        shifts << shift(i);
    for (int i = 0; i < items.size(); i++) {
        items[i].placement->loc[XX] += shifts[i].x();
        items[i].placement->loc[YY] += shifts[i].y();
    }
}

void PositionLock::updateItems(QGraphicsScene *scene)
{
    menuScene = nullptr;
    menuItem  = nullptr;
    const QList<QGraphicsItem *> items = scene->items();
    for (QGraphicsItem *item : items) {
        Target target;
        if (findTarget(item, target) && target.placement.value().locked) {
            item->setFlag(QGraphicsItem::ItemIsMovable, false);
            item->setToolTip(QObject::tr("%1 (position locked)").arg(item->toolTip()));
        }
    }
}

void PositionLock::addToMenu(QMenu &menu, QGraphicsItem *item)
{
    Target target;
    if (!findTarget(item, target))
        return;
    menuItem = item;
    if (target.placement.value().locked)
        addAction(menu, QObject::tr("Unlock Position"),
                  QObject::tr("Place this object relative to the other objects again"), UnlockItem);
    else
        addAction(menu, QObject::tr("Lock Position"),
                  QObject::tr("Keep this object at its position on the page when other objects change"), LockItem);
}

void PositionLock::addPageActions(QMenu &menu, QGraphicsScene *scene)
{
    menuScene = scene;
    if (!findTargets(scene->items(), false).isEmpty())
        addAction(menu, QObject::tr("Lock All Positions"),
                  QObject::tr("Keep all objects at their positions on the page"), LockAll);
    if (!findTargets(scene->items(), true).isEmpty())
        addAction(menu, QObject::tr("Unlock All Positions"),
                  QObject::tr("Place all objects relative to each other again"), UnlockAll);
}

bool PositionLock::trigger(QAction *action)
{
    const int type = action ? action->property(LockProperty).toInt() : 0;
    if (!type)
        return false;
    const bool all    = type == LockAll || type == UnlockAll;
    const bool locked = type == LockItem || type == LockAll;
    if (all ? !menuScene : !menuItem)
        return true;

    // the items are deleted when the page is displayed again
    QList<Target> targets = findTargets(all ? menuScene->items() : QList<QGraphicsItem *>() << menuItem, !locked);
    menuScene = nullptr;
    menuItem  = nullptr;
    if (targets.isEmpty())
        return true;
    gui->beginMacro(locked ? "LockPosition" : "UnlockPosition");
    for (Target &target : targets) {
        if (locked)
            lock(target);
        else
            unlock(target);
    }
    gui->endMacro();
    return true;
}
