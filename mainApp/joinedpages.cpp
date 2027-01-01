/****************************************************************************
 *
 * This file is part of LPub3D. It is distributed under the terms of the GNU Public Licence (GPL)
 * version 3, see the file LICENSE.GPL.
 *
 ***************************************************************************/

#include "joinedpages.h"

#include <functional>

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
            if (background->callout->joined) {
                result.joined << background;
                result.bounds |= background->sceneBoundingRect();
            }
        }
    }
    return result;
}

using NewScale = std::function<qreal(qreal)>;

/* change the scale of the steps of a group, a submodel can be a part of the model with the other group */
void scaleGroup(const QList<Step *> &steps, bool onlyOwn, const NewScale &newScale)
{
    // lines may be added: from the last to the first
    for (int i = steps.size() - 1; i >= 0; i--) {
        FloatMeta meta = steps[i]->csiStepMeta.modelScale;
        const Where here = meta.here(), top = steps[i]->topOfStep();
        const bool own = here.modelName == top.modelName && here.lineNumber >= top.lineNumber &&
                         here.lineNumber <= steps[i]->bottomOfStep().lineNumber;
        if (onlyOwn && !own)
            continue;
        const float scale = float(qRound(newScale(qreal(meta.value())) * 10000.0) / 10000.0);
        if (qAbs(scale - meta.value()) < 0.00005f)
            continue;
        meta.setValue(scale);
        lpub->mi.setMetaOfStep(top, steps[i]->bottomOfStep(), &meta);
    }
}

void scaleSteps(const PageItems &items, const NewScale &newScale)
{
    // the lines of the callouts are replaced, those of the steps may be added
    for (CalloutBackgroundItem *background : items.joined) {
        const Where top = background->callout->topOfCallout();
        const int bottom = background->callout->bottomOfCallout().lineNumber;
        FloatMeta meta = background->callout->meta.LPub.callout.csi.modelScale;
        const QString line = QString("0 !LPUB CALLOUT ASSEM MODEL_SCALE %1").arg(newScale(qreal(meta.value())), 0, 'f', 4);
        for (int i = top.lineNumber; i <= bottom; i++) {
            const QString old = lpub->ldrawFile.readLine(top.modelName, i);
            if (old.contains("CALLOUT ASSEM MODEL_SCALE")) {
                if (old != line)
                    gui->replaceLine(Where(top.modelName, i), line);
                break;
            }
        }
        const QList<Step *> steps = StepCamera::stepsOf(background->callout);
        scaleGroup(steps, true, newScale);
    }
    scaleGroup(StepCamera::groupSteps(), false, newScale);
}

QRectF pageArea()
{
    const QSizeF pageSize(lpub->pageSize(lpub->page.meta.LPub.page, XX), lpub->pageSize(lpub->page.meta.LPub.page, YY));
    const qreal  border = 0.03 * qMin(pageSize.width(), pageSize.height());
    return QRectF(QPointF(0, 0), pageSize).adjusted(border, border, -border, -border);
}

/* the part of the size of all groups that changes with the scale */
QSizeF scalableSize(const PageItems &items)
{
    // groups below each other need the sum of the heights, groups side by side that of the widths
    QSizeF size = items.group->steps()->scalableSize(0.0);
    QRectF used = items.group->mapRectToScene(items.group->rect());
    for (CalloutBackgroundItem *background : items.joined) {
        const QSizeF add  = background->callout->scalableSize(0.7);
        const QRectF rect = background->sceneBoundingRect();
        const bool beside = rect.left() > used.right() - 0.1 * rect.width() || rect.right() < used.left() + 0.1 * rect.width();
        size = beside ? QSizeF(size.width() + add.width(), qMax(size.height(), add.height()))
                      : QSizeF(qMax(size.width(), add.width()), size.height() + add.height());
        used |= rect;
    }
    return size;
}

/* everything in the middle of the page. The joined groups move with the step group. */
void centrePage()
{
    for (int pass = 0; pass < 3; pass++) {
        const PageItems items = pageItems();
        if (!items.group)
            return;
        const QPointF distance = pageArea().center() - items.bounds.center();
        if (qAbs(distance.x()) <= 1.5 && qAbs(distance.y()) <= 1.5)
            break;
        PositionLock::move(items.group, distance);
        Gui::displayPageInMacro();
    }
}

/* everything on the page and in the middle of it */
void fitPage()
{
    // numbers, parts lists and margins keep their size, so the scale is estimated again with the new sizes
    for (int pass = 0; pass < 6; pass++) {
        const PageItems items = pageItems();
        if (!items.group || items.joined.isEmpty())
            return;
        const QSizeF space = pageArea().size() - items.bounds.size();
        if (space.width() >= 0 && space.height() >= 0)
            break;
        const QSizeF scalable = scalableSize(items);
        if (scalable.width() <= 0 || scalable.height() <= 0)
            break;
        const qreal scale = qBound(0.3, 1.0 + qMin((space.width()  - 2) / scalable.width(),
                                                   (space.height() - 2) / scalable.height()), 0.99);
        scaleSteps(items, [scale](qreal old) { return old * scale; });
        Gui::displayPageInMacro();
    }
    centrePage();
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

bool JoinedPages::hasJoined(QGraphicsScene *scene)
{
    const QList<QGraphicsItem *> items = scene ? scene->items() : QList<QGraphicsItem *>();
    for (QGraphicsItem *item : items)
        if (CalloutBackgroundItem *background = dynamic_cast<CalloutBackgroundItem *>(item))
            if (background->callout->joined)
                return true;
    return false;
}

void JoinedPages::autoSize()
{
    PageItems items = pageItems();
    if (!items.group || items.joined.isEmpty())
        return;

    // start with the smallest scale
    QList<Step *> steps = StepCamera::groupSteps();
    for (CalloutBackgroundItem *background : items.joined)
        steps << StepCamera::stepsOf(background->callout);
    qreal scale = 20.0, largest = 0.0;
    for (Step *step : steps) {
        scale   = qMin(scale, qreal(step->csiStepMeta.modelScale.value()));
        largest = qMax(largest, qreal(step->csiStepMeta.modelScale.value()));
    }
    const auto space = [](const PageItems &items) {
        const QSizeF left = pageArea().size() - items.bounds.size();
        return qMin(left.width(), left.height());
    };
    const qreal first = space(items);
    if (largest - scale < 0.0001 && first >= 0.0 && first <= 6.0)
        return;     // no empty undo step

    const auto rounded = [](qreal scale) { return qRound(qBound(0.01, scale, 20.0) * 10000.0) / 10000.0; };
    const auto sameScale = [](qreal scale) {
        scaleSteps(pageItems(), [scale](qreal) { return scale; });
        Gui::displayPageInMacro();
    };
    gui->beginMacro("AutoSizeSteps");
    // parts lists, numbers and margins keep their size: between the largest that fits and the smallest that does not
    qreal fits = 0.0, tooLarge = 0.0;
    scale = rounded(scale);
    for (int pass = 0; pass < 10; pass++) {
        sameScale(scale);
        items = pageItems();
        if (!items.group)
            break;
        const qreal left = space(items);
        if (left >= 0.0)
            fits = qMax(fits, scale);
        else
            tooLarge = tooLarge > 0.0 ? qMin(tooLarge, scale) : scale;
        if ((left >= 0.0 && left <= 4.0) || (fits > 0.0 && tooLarge > 0.0 && tooLarge / fits < 1.004))
            break;
        const QSizeF change = pageArea().size() - items.bounds.size(), scalable = scalableSize(items);
        qreal next = scale;
        if (scalable.width() > 0.0 && scalable.height() > 0.0)
            next *= 1.0 + qMin((change.width() - 2.0) / scalable.width(), (change.height() - 2.0) / scalable.height());
        if (tooLarge > 0.0 && next >= tooLarge)
            next = (fits + tooLarge) / 2.0;
        if (next <= fits)
            next = tooLarge > 0.0 ? (fits + tooLarge) / 2.0 : fits * 1.1;
        next = rounded(next);
        if (qAbs(next - scale) < 0.00005)
            break;
        scale = next;
    }
    if (fits > 0.0 && qAbs(fits - scale) > 0.00005)
        sameScale(fits);
    centrePage();
    gui->endMacro();
}

void JoinedPages::useGroupStyle(Callout *callout, const Where &here)
{
    callout->joined = true;

    const Where top = callout->topOfCallout();
    const auto isSet = [&](LeafMeta &meta) {
        const Where line = meta.here();
        return line.modelName == top.modelName && line.lineNumber > top.lineNumber && line.lineNumber <= here.lineNumber;
    };
    // only the values, the settings keep their own commands
    const auto margins = [&](MarginsMeta &to, MarginsMeta &from) {
        if (!isSet(to))
            to.setValuesInches(from.valueInches(XX), from.valueInches(YY));
    };
    const auto values = [&](auto &to, auto &from) {
        if (!isSet(to)) {
            auto value = from.value();
            to.setValue(value);
        }
    };
    const auto border = [&](BorderMeta &to, BorderData value) {
        if (!isSet(to))
            to.setValueInches(value);
    };

    CalloutMeta   &to   = callout->meta.LPub.callout;
    MultiStepMeta &from = callout->meta.LPub.multiStep;

    BackgroundData none;
    none.type = BackgroundData::BgTransparent;
    if (!isSet(to.background))
        to.background.setValue(none);
    BorderData noBorder;
    noBorder.type      = BorderData::BdrNone;
    noBorder.line      = BorderData::BdrLnNone;
    noBorder.thickness = 0.0f;
    noBorder.margin[0] = noBorder.margin[1] = 0.0f;
    border(to.border, noBorder);

    values(to.stepNum.font,           from.stepNum.font);
    values(to.stepNum.color,          from.stepNum.color);
    values(to.stepNum.placement,      from.stepNum.placement);
    margins(to.stepNum.margin,        from.stepNum.margin);
    values(to.csi.placement,          from.csi.placement);
    margins(to.csi.margin,            from.csi.margin);
    values(to.pli.placement,          from.pli.placement);
    margins(to.pli.margin,            from.pli.margin);
    values(to.pli.perStep,            from.pli.perStep);
    values(to.subModel.placement,     from.subModel.placement);
    margins(to.subModel.margin,       from.subModel.margin);
    values(to.rotateIcon.placement,   from.rotateIcon.placement);
    margins(to.rotateIcon.margin,     from.rotateIcon.margin);
    border(to.rotateIcon.border,      from.rotateIcon.border.valueInches());
    border(to.rotateIcon.arrow,       from.rotateIcon.arrow.valueInches());
    values(to.rotateIcon.background,  from.rotateIcon.background);
    values(to.sep,                    from.sep);
    values(to.justifyStep,            from.justifyStep);

    // the step of the page with this callout can be moved, this is not for the steps of the submodel
    from.stepOffset.pop();
    from.stepOffset.setValues(0.0f, 0.0f);
}
