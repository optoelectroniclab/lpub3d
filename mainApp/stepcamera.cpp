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
#include <QRegularExpression>

#include "callout.h"
#include "csiitem.h"
#include "lpub.h"
#include "ranges.h"
#include "ranges_element.h"
#include "step.h"

namespace
{

const char CameraProperty[] = "stepCamera";
const char ScaleProperty[]  = "stepScale";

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

/* the settings of a step in a step group, these are not the settings of a single step */
QStringList groupStepLines(Step *step)
{
    CameraAnglesMeta angles = lpub->page.meta.LPub.multiStep.csi.cameraAngles;
    angles.setValue(step->csiStepMeta.cameraAngles.value());
    FloatMeta scale = lpub->page.meta.LPub.multiStep.csi.modelScale;
    scale.setValue(step->csiStepMeta.modelScale.value());
    return { angles.format(true/*local*/, false/*global*/), scale.format(true/*local*/, false/*global*/) };
}

/*
 * Set these lines for the step between two lines, returns the number of lines that were added.
 * The lines are inserted before the first part and before everything that belongs to it.
 */
int setGroupStepLines(const QString &modelName, int first, int last, const QStringList &newLines)
{
    static const QRegularExpression setting("^\\s*0\\s+!?LPUB\\s+MULTI_STEP\\s+ASSEM\\s+(CAMERA_ANGLES|MODEL_SCALE)\\s+LOCAL\\b");
    static const QRegularExpression content("^\\s*([1-5]\\s|0\\s+(MLCAD|GHOST|BUFEXCHG|SYNTH|!?LEOCAD\\s+GROUP)\\b|"
                                            "0\\s+!?LPUB\\s+(PART_|(?!MULTI_STEP\\b).*\\bBEGIN\\b))");
    static const QRegularExpression callout("^\\s*0\\s+!?LPUB\\s+CALLOUT\\s+(BEGIN|END)\\b");
    int insertAt = -1;
    bool inCallout = false;
    QList<int> oldLines;
    for (int i = first; i <= last; i++) {
        const QString line = lpub->ldrawFile.readLine(modelName, i);
        if (insertAt < 0 && line.contains(content))
            insertAt = i;
        const QRegularExpressionMatch match = callout.match(line);
        if (match.hasMatch())
            inCallout = match.captured(1) == QLatin1String("BEGIN");
        else if (!inCallout && line.contains(setting))
            oldLines.prepend(i);
    }
    if (insertAt < 0)
        return 0;
    for (int line : oldLines) {
        gui->deleteLine(Where(modelName, line));
        if (line < insertAt)
            insertAt--;
    }
    for (int i = newLines.size() - 1; i >= 0; i--)
        gui->insertLine(Where(modelName, insertAt), newLines[i]);
    return int(newLines.size() - oldLines.size());
}

} // namespace

void StepCamera::addNextSteps(Step *lastStep, const Where &topOfSteps, const Where &bottomOfSteps, int count)
{
    if (!lastStep || count < 1)
        return;

    // the next steps with parts
    static const QRegularExpression stepEnd("^\\s*0\\s+(STEP|ROTSTEP)\\b");
    static const QRegularExpression part("^\\s*[1-5]\\s");
    const QString modelName = bottomOfSteps.modelName;
    const int size = lpub->ldrawFile.size(modelName);
    QList<QPair<int,int>> ranges;
    int first = lastStep->bottomOfStep().lineNumber + 1;
    bool parts = false;
    for (int i = first; i < size && ranges.size() < count; i++) {
        const QString line = lpub->ldrawFile.readLine(modelName, i);
        parts |= line.contains(part);
        const bool end = line.contains(stepEnd);
        if (end || i == size - 1) {
            if (parts)
                ranges.prepend(qMakePair(first, i));
            first = i + 1;
            parts = false;
        }
    }

    if (ranges.isEmpty())
        return;

    const QStringList newLines = groupStepLines(lastStep);
    const bool group = lpub->page.relativeType == StepGroupType;

    gui->beginMacro("AddNextSteps");
    // from bottom to top, so the lines above keep their numbers
    for (const QPair<int,int> &range : ranges)
        setGroupStepLines(modelName, range.first, range.second, newLines);
    Where bottom = bottomOfSteps;
    if (!group)
        bottom.lineNumber += setGroupStepLines(modelName, lastStep->topOfStep().lineNumber,
                                               lastStep->bottomOfStep().lineNumber, newLines);
    static const QRegularExpression groupEnd("^\\s*0\\s+!?LPUB\\s+MULTI_STEP\\s+END\\b");
    for (int i = 0; i < ranges.size(); i++) {
        lpub->mi.addNextMultiStep(topOfSteps, bottom);
        // the group now ends after the added step
        int line = bottom.lineNumber + 1;
        while (line < lpub->ldrawFile.size(modelName) && !lpub->ldrawFile.readLine(modelName, line).contains(groupEnd))
            line++;
        bottom.lineNumber = line - 1;
    }
    gui->endMacro();
}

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

void StepCamera::addScaleMenu(QMenu &menu)
{
    // the different sizes, in the order of the steps
    QList<float>       scales;
    QList<QStringList> numbers;
    const QList<Step *> steps = groupSteps();
    if (steps.size() < 2)
        return;
    for (Step *step : steps) {
        const float scale = step->csiStepMeta.modelScale.value();
        int i = 0;
        while (i < scales.size() && qAbs(scales[i] - scale) >= 0.00005f)
            i++;
        if (i == scales.size()) {
            scales  << scale;
            numbers << QStringList();
        }
        numbers[i] << QString::number(step->stepNumber.number);
    }

    QMenu *subMenu = menu.addMenu(QIcon(":/resources/scale.png"), QObject::tr("Same Size for All Steps"));
    subMenu->menuAction()->setStatusTip(QObject::tr("Show the assemblies of all steps of this group in the same scale"));
    subMenu->setEnabled(scales.size() > 1);
    for (int i = 0; i < scales.size(); i++) {
        QAction *action = subMenu->addAction((numbers[i].size() == 1 ? QObject::tr("Like Step %1 (Scale %2)")
                                                                     : QObject::tr("Like Steps %1 (Scale %2)"))
                                             .arg(numbers[i].join(", ")).arg(double(scales[i]), 0, 'f', 2));
        action->setStatusTip(QObject::tr("Use this scale for the assemblies of all steps of this group"));
        action->setProperty(ScaleProperty, scales[i]);
    }
}

bool StepCamera::triggerScale(QAction *action)
{
    const QVariant scale = action ? action->property(ScaleProperty) : QVariant();
    if (!scale.isValid())
        return false;
    const QList<Step *> steps = groupSteps();
    gui->beginMacro("SameStepSize");
    // lines are added, so from the last to the first step
    for (int i = steps.size() - 1; i >= 0; i--) {
        FloatMeta meta = steps[i]->csiStepMeta.modelScale;
        if (qAbs(meta.value() - scale.toFloat()) < 0.00005f)
            continue;
        meta.setValue(scale.toFloat());
        lpub->mi.setMetaOfStep(steps[i]->topOfStep(), steps[i]->bottomOfStep(), &meta);
    }
    gui->endMacro();
    return true;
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
