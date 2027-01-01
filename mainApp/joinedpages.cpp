/****************************************************************************
 *
 * This file is part of LPub3D. It is distributed under the terms of the GNU Public Licence (GPL)
 * version 3, see the file LICENSE.GPL.
 *
 ***************************************************************************/

#include "joinedpages.h"

#include <QGraphicsScene>

#include "lpub.h"
#include "callout.h"
#include "calloutbackgrounditem.h"
#include "csiitem.h"
#include "positionlock.h"
#include "ranges_item.h"
#include "step.h"
#include "stepcamera.h"
#include "submodelpages.h"
#include "submodelusage.h"

namespace {

void applyEdits(const QList<LineEdit> &edits)
{
    for (const LineEdit &edit : edits) {
        const Where here(edit.modelName, edit.lineNumber);
        switch (edit.type) {
        case LineEdit::Insert:  gui->insertLine(here, edit.line);  break;
        case LineEdit::Replace: gui->replaceLine(here, edit.line); break;
        case LineEdit::Delete:  gui->deleteLine(here);             break;
        }
    }
}

/* number of the page with the callout of the submodel, 0 if there is none */
int pageOf(const QString &modelName, const QString &submodel, bool mirrored)
{
    Gui::maxPages = -1;
    lpub->ldrawFile.unrendered();       // submodels that were already drawn are not counted
    lpub->ldrawFile.countInstances();
    gui->countPages();
    const QStringList lines = lpub->ldrawFile.contents(modelName);
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages()) {
        if (structure.models()[page.model].modelName.compare(modelName, Qt::CaseInsensitive) != 0)
            continue;
        for (const JoinedSubmodel &joined : SubmodelPages::joinedSubmodels(lines, page.top, page.bottom))
            if (joined.mirrored == mirrored && joined.submodel.compare(submodel, Qt::CaseInsensitive) == 0)
                return page.number;
    }
    return 0;
}

struct PageItems
{
    MultiStepRangesBackgroundItem  *group = nullptr;
    QList<CalloutBackgroundItem *>  joined;
    QRectF                          bounds;
};

PageItems pageItems()
{
    PageItems result;
    const QList<Step *> steps = StepCamera::groupSteps();
    if (steps.isEmpty() || !steps.first()->csiItem || !steps.first()->csiItem->scene())
        return result;
    const QList<QGraphicsItem *> items = steps.first()->csiItem->scene()->items();
    for (QGraphicsItem *item : items) {
        if (MultiStepRangesBackgroundItem *group = dynamic_cast<MultiStepRangesBackgroundItem *>(item)) {
            result.group = group;
            result.bounds |= group->mapRectToScene(group->rect());
        } else if (CalloutBackgroundItem *background = dynamic_cast<CalloutBackgroundItem *>(item)) {
            if (JoinedPages::isJoined(background->callout)) {
                result.joined << background;
                result.bounds |= background->sceneBoundingRect();
            }
        }
    }
    return result;
}

void scaleSteps(const PageItems &items, qreal scale)
{
    // the lines of the callouts are replaced, those of the steps may be added: from the last to the first
    for (CalloutBackgroundItem *background : items.joined) {
        const Where top = background->callout->topOfCallout();
        const int bottom = background->callout->bottomOfCallout().lineNumber;
        FloatMeta meta = background->callout->meta.LPub.callout.csi.modelScale;
        const QString line = QString("0 !LPUB CALLOUT ASSEM MODEL_SCALE %1").arg(qreal(meta.value()) * scale, 0, 'f', 4);
        for (int i = top.lineNumber; i <= bottom; i++) {
            if (lpub->ldrawFile.readLine(top.modelName, i).contains("CALLOUT ASSEM MODEL_SCALE")) {
                gui->replaceLine(Where(top.modelName, i), line);
                break;
            }
        }
    }
    const QList<Step *> steps = StepCamera::groupSteps();
    for (int i = steps.size() - 1; i >= 0; i--) {
        FloatMeta meta = steps[i]->csiStepMeta.modelScale;
        meta.setValue(float(qRound(qreal(meta.value()) * scale * 10000.0) / 10000.0));
        lpub->mi.setMetaOfStep(steps[i]->topOfStep(), steps[i]->bottomOfStep(), &meta);
    }
}

/* everything on the page and in the middle of it */
void fitPage()
{
    const QSizeF pageSize(lpub->pageSize(lpub->page.meta.LPub.page, XX), lpub->pageSize(lpub->page.meta.LPub.page, YY));
    const qreal  border = 0.03 * qMin(pageSize.width(), pageSize.height());
    const QRectF area   = QRectF(QPointF(0, 0), pageSize).adjusted(border, border, -border, -border);

    // numbers, parts lists and margins keep their size, so the scale is estimated again with the new sizes
    for (int pass = 0; pass < 6; pass++) {
        const PageItems items = pageItems();
        if (!items.group || items.joined.isEmpty())
            return;
        const QSizeF space = area.size() - items.bounds.size();
        if (space.width() >= 0 && space.height() >= 0)
            break;
        QSizeF scalable = items.group->steps()->scalableSize(0.0);
        for (CalloutBackgroundItem *background : items.joined) {
            const QSizeF size = background->callout->scalableSize(0.7);
            scalable = QSizeF(qMax(scalable.width(), size.width()), scalable.height() + size.height());
        }
        if (scalable.width() <= 0 || scalable.height() <= 0)
            break;
        const qreal scale = 1.0 + qMin(0.0, qMin((space.width() - 2) / scalable.width(), (space.height() - 2) / scalable.height()));
        scaleSteps(items, qBound(0.3, scale, 0.99));
        Gui::displayPageInMacro();
    }

    // the callouts move with the step group
    for (int pass = 0; pass < 3; pass++) {
        const PageItems items = pageItems();
        if (!items.group)
            return;
        const QPointF distance = area.center() - items.bounds.center();
        if (qAbs(distance.x()) <= 1.5 && qAbs(distance.y()) <= 1.5)
            break;
        PositionLock::move(items.group, distance);
        Gui::displayPageInMacro();
    }
}

} // namespace

bool JoinedPages::join(const QString &modelName, int top, int bottom,
                       const QList<QPair<QString, bool>> &submodels, QString &error)
{
    const QList<LineEdit> edits = SubmodelPages::joinSubmodels(LDrawModelSource(&lpub->ldrawFile), SubmodelUsages::models(),
                                                               modelName, top, bottom, submodels, error);
    if (edits.isEmpty())
        return false;
    gui->beginMacro("joinSubmodels");
    applyEdits(edits);
    const int number = pageOf(modelName, submodels.first().first, submodels.first().second);
    if (number) {
        Gui::displayPageNum = number;
        Gui::displayPageInMacro();
        fitPage();
    }
    Gui::maxPages = -1;
    gui->endMacro();
    return true;
}

bool JoinedPages::separate(const QString &modelName, int top, int bottom)
{
    const QList<LineEdit> edits = SubmodelPages::separateSubmodels(LDrawModelSource(&lpub->ldrawFile), modelName, top, bottom);
    if (edits.isEmpty())
        return false;
    SubmodelUsages::keepPage();
    Gui::maxPages = -1;
    gui->beginMacro("separateSubmodels");
    applyEdits(edits);
    gui->endMacro();
    return true;
}

bool JoinedPages::separate(Callout *callout)
{
    const Where top = callout->topOfCallout();
    const int bottom = callout->bottomOfCallout().lineNumber;
    // the last one on the page: then the page becomes as it was before
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages())
        if (Gui::pagesReady && page.top <= top.lineNumber && bottom <= page.bottom &&
            structure.models()[page.model].modelName.compare(top.modelName, Qt::CaseInsensitive) == 0 &&
            SubmodelPages::joinedSubmodels(lpub->ldrawFile.contents(top.modelName), page.top, page.bottom).size() == 1)
            return separate(top.modelName, page.top, page.bottom);
    return separate(top.modelName, top.lineNumber, bottom);
}

bool JoinedPages::isJoined(Callout *callout)
{
    const Where top = callout->topOfCallout();
    return !SubmodelPages::joinedSubmodels(lpub->ldrawFile.contents(top.modelName), top.lineNumber,
                                           callout->bottomOfCallout().lineNumber).isEmpty();
}
