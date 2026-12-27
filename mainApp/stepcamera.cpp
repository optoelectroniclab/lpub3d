/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "stepcamera.h"

#include <QAction>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>

#include "callout.h"
#include "csiitem.h"
#include "lpub.h"
#include "ranges.h"
#include "ranges_element.h"
#include "step.h"

namespace
{

const char CameraProperty[] = "stepCamera";

enum CameraAction { CopyAngles = 1, PasteAngles };

bool             copied = false;
CameraAnglesData copiedAngles;

bool sameAngles(const CameraAnglesData &a, const CameraAnglesData &b)
{
    return a.cameraView == b.cameraView && a.customViewpoint == b.customViewpoint &&
           qAbs(a.angles[0] - b.angles[0]) < 0.05f && qAbs(a.angles[1] - b.angles[1]) < 0.05f;
}

/* the settings of the step with other angles */
CameraAnglesMeta withAngles(Step *step, const CameraAnglesData &data)
{
    CameraAnglesMeta meta = step->csiStepMeta.cameraAngles;
    CameraAnglesData value = meta.value();
    value.cameraView      = data.cameraView;
    value.customViewpoint = data.customViewpoint;
    value.angles[0]       = data.angles[0];
    value.angles[1]       = data.angles[1];
    meta.setValue(value);
    return meta;
}

void setStep(Step *step, const CameraAnglesData &data)
{
    if (sameAngles(step->csiStepMeta.cameraAngles.value(), data))
        return;
    CameraAnglesMeta meta = withAngles(step, data);
    lpub->mi.setMetaOfStep(step->topOfStep(), step->bottomOfStep(), &meta);
}

} // namespace

QList<Step *> StepCamera::groupSteps()
{
    QList<Step *> steps;
    if (lpub->page.relativeType != StepGroupType)
        return steps;
    for (AbstractStepsElement *element : lpub->page.list) {
        Range *range = dynamic_cast<Range *>(element);
        if (!range)
            continue;
        for (AbstractRangeElement *rangeElement : range->list)
            if (Step *step = dynamic_cast<Step *>(rangeElement))
                steps << step;
    }
    return steps;
}

Step *StepCamera::groupStep(const Where &topOfStep)
{
    const QList<Step *> steps = groupSteps();
    for (Step *step : steps)
        if (step->topOfStep() == topOfStep)
            return step;
    return nullptr;
}

StepCamera::Scope StepCamera::askScope(Step *step, const CameraAnglesData &data)
{
    const QList<Step *> steps = groupSteps();
    if (!steps.contains(step))
        return OnlyThisStep;
    bool others = false;
    for (Step *other : steps)
        others |= other != step && !sameAngles(other->csiStepMeta.cameraAngles.value(), data);
    if (!others)
        return OnlyThisStep;

    QMessageBox box(QMessageBox::Question, QObject::tr("Camera Angles"),
                    QObject::tr("Use these camera angles for all steps of this group?"), QMessageBox::Cancel, gui);
    QPushButton *all  = box.addButton(QObject::tr("All Steps"), QMessageBox::YesRole);
    QPushButton *only = box.addButton(QObject::tr("Only This Step"), QMessageBox::NoRole);
    box.setDefaultButton(only);
    box.exec();
    return box.clickedButton() == all ? AllSteps : box.clickedButton() == only ? OnlyThisStep : Cancelled;
}

void StepCamera::setStepsAfter(Step *step, const CameraAnglesData &data)
{
    const QList<Step *> steps = groupSteps();
    for (int i = steps.size() - 1; i > steps.indexOf(step); i--)
        setStep(steps[i], data);
}

void StepCamera::setStepsBefore(Step *step, const CameraAnglesData &data)
{
    const QList<Step *> steps = groupSteps();
    for (int i = steps.indexOf(step) - 1; i >= 0; i--)
        setStep(steps[i], data);
}

void StepCamera::setGroupStep(Step *step, const CameraAnglesData &data)
{
    const Scope scope = askScope(step, data);
    if (scope == Cancelled)
        return;
    gui->beginMacro("CameraAngles");
    if (scope == AllSteps)
        setStepsAfter(step, data);
    setStep(step, data);
    if (scope == AllSteps)
        setStepsBefore(step, data);
    gui->endMacro();
}

void StepCamera::addToMenu(QMenu &menu, CsiItem *item)
{
    if (!item->step)
        return;
    QAction *copy = menu.addAction(QIcon(":/resources/copy.png"), QObject::tr("Copy Camera Angles"));
    copy->setStatusTip(QObject::tr("Copy the camera angles of this assembly, to use them for another one"));
    copy->setProperty(CameraProperty, int(CopyAngles));
    if (!copied)
        return;
    QAction *paste = menu.addAction(QIcon(":/resources/paste.png"), QObject::tr("Paste Camera Angles (%1, %2)")
                                    .arg(double(copiedAngles.angles[0])).arg(double(copiedAngles.angles[1])));
    paste->setStatusTip(QObject::tr("Use the copied camera angles for this assembly"));
    paste->setProperty(CameraProperty, int(PasteAngles));
}

bool StepCamera::trigger(QAction *action, CsiItem *item)
{
    const int type = action ? action->property(CameraProperty).toInt() : 0;
    if (!type)
        return false;
    Step *step = item->step;
    if (type == CopyAngles) {
        copiedAngles = step->csiStepMeta.cameraAngles.value();
        copied = true;
    } else if (groupSteps().contains(step)) {
        setGroupStep(step, copiedAngles);
    } else if (!sameAngles(step->csiStepMeta.cameraAngles.value(), copiedAngles)) {
        item->storeCameraAngles(withAngles(step, copiedAngles));
    }
    return true;
}
