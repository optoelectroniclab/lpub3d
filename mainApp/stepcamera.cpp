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

#include "lc_global.h"
#include "lc_application.h"

#include "callout.h"
#include "csiitem.h"
#include "lpub.h"
#include "ranges.h"
#include "ranges_element.h"
#include "step.h"
#include "viewsection.h"

namespace
{

const char CameraProperty[] = "stepCamera";

enum CameraAction { CopyAngles = 1, PasteAngles, DefaultProjection, Perspective, Orthographic, GroupProjection, WholeAssembly };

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

bool isDefined(BoolMeta &projection)
{
    return projection.here().modelName != QLatin1String("undefined");
}

/* the image of a submodel that is an inset, its settings are in the model that shows it */
bool isInset(Step *step)
{
    Callout *callout = step->calledOut ? step->callout() : nullptr;
    return callout && callout->meta.LPub.callout.begin.value() != CalloutBeginMeta::Unassembled;
}

/* the lines with the settings of this assembly image */
Where topOfSettings(Step *step)
{
    return isInset(step) ? step->callout()->topOfCallout() : step->topOfStep();
}

Where bottomOfSettings(Step *step)
{
    return isInset(step) ? step->callout()->bottomOfCallout() : step->bottomOfStep();
}

/* the projection is set only for this step */
bool hasProjection(Step *step)
{
    BoolMeta &projection = step->csiStepMeta.isOrtho;
    const Where here = projection.here(), top = topOfSettings(step), bottom = bottomOfSettings(step);
    return projection.pushed && here.modelName == top.modelName &&
           here.lineNumber >= top.lineNumber && here.lineNumber <= bottom.lineNumber;
}

/* set the projection of a step, or remove it to use the default */
void setProjection(Step *step, bool individual, bool ortho)
{
    const bool exists = hasProjection(step);
    BoolMeta projection = step->csiStepMeta.isOrtho;
    if (!individual) {
        if (exists)
            lpub->mi.deleteMeta(projection.here());
        return;
    }
    if (exists && projection.value() == ortho)
        return;
    projection.setValue(ortho);
    const Where top = topOfSettings(step);
    if (isInset(step) && !exists)
        lpub->mi.appendMeta(top, projection.format(true/*local*/, false/*global*/));    // before the line of the submodel
    else
        lpub->mi.setMetaOfStep(top, bottomOfSettings(step), &projection);
}

/* a section of the assembly is set for this step */
bool hasOwnSection(Step *step)
{
    StringListMeta &section = step->csiStepMeta.viewSection;
    const Where here = section.here(), top = topOfSettings(step), bottom = bottomOfSettings(step);
    return section.pushed && here.modelName == top.modelName &&
           here.lineNumber >= top.lineNumber && here.lineNumber <= bottom.lineNumber;
}

/* set or remove the section of a step */
void setSection(Step *step, const QStringList &values)
{
    const bool exists = hasOwnSection(step);
    StringListMeta section = step->csiStepMeta.viewSection;
    if (values.isEmpty()) {
        if (exists)
            lpub->mi.deleteMeta(section.here());
        return;
    }
    section.setValue(values, true/*nodelim*/);
    const Where top = topOfSettings(step);
    if (isInset(step) && !exists)
        lpub->mi.appendMeta(top, section.format(true/*local*/, false/*global*/).trimmed());    // before the line of the submodel
    else
        lpub->mi.setMetaOfStep(top, bottomOfSettings(step), &section);
}

/*
 * The camera, the size and the frame of an assembly as lines for a step in a step group.
 * The settings are those of a step, a single step (ASSEM) or a step group (MULTI_STEP ASSEM).
 */
template <class Settings>
QStringList groupStepLines(Settings &settings)
{
    CameraAnglesMeta angles = lpub->page.meta.LPub.multiStep.csi.cameraAngles;
    angles.setValue(settings.cameraAngles.value());
    FloatMeta scale = lpub->page.meta.LPub.multiStep.csi.modelScale;
    scale.setValue(settings.modelScale.value());
    QStringList lines = { angles.format(true/*local*/, false/*global*/), scale.format(true/*local*/, false/*global*/) };
    if (isDefined(settings.isOrtho)) {
        BoolMeta projection = lpub->page.meta.LPub.multiStep.csi.isOrtho;
        projection.setValue(settings.isOrtho.value());
        lines << projection.format(true/*local*/, false/*global*/);
    }
    if (ViewSection(settings.viewSection.value()).isValid()) {
        StringListMeta section = lpub->page.meta.LPub.multiStep.csi.viewSection;
        section.setValue(settings.viewSection.value(), true/*nodelim*/);
        lines << section.format(true/*local*/, false/*global*/).trimmed();
    }
    return lines;
}

/* the settings that the step between two lines has now, where it is not on this page yet */
QStringList ownStepLines(const QString &modelName, int first, int last)
{
    static const QRegularExpression setting("^\\s*0\\s+!?LPUB\\s+(MULTI_STEP\\s+)?ASSEM\\s");
    static const QRegularExpression group("^\\s*0\\s+!?LPUB\\s+MULTI_STEP\\s+(BEGIN|END)\\b");

    // in a step group if the next border of a group is its end
    bool inGroup = false;
    for (int i = first; i < lpub->ldrawFile.size(modelName); i++) {
        const QRegularExpressionMatch match = group.match(lpub->ldrawFile.readLine(modelName, i));
        if (match.hasMatch()) {
            inGroup = match.captured(1) == QLatin1String("END") || i <= last;
            // the end of the group before this step
            if (match.captured(1) == QLatin1String("END") && i <= last) {
                first = i + 1;
                inGroup = false;
                continue;
            }
            break;
        }
    }

    Meta meta = lpub->page.meta;
    meta.pop();     // without the settings of the steps on the page
    for (int i = first; i <= last; i++) {
        QString line = lpub->ldrawFile.readLine(modelName, i);
        Where here(modelName, i);
        if (line.contains(setting))
            meta.parse(line, here);
    }
    return inGroup ? groupStepLines(meta.LPub.multiStep.csi) : groupStepLines(meta.LPub.assem);
}

enum AddedSettings { CancelAdding, OwnSettings, SettingsOfPage };

/* ask which settings the added steps get. Does not ask if they are the same. */
AddedSettings askAddedSettings(const QStringList &pageLines, const QList<QStringList> &ownLines)
{
    bool same = true;
    for (const QStringList &lines : ownLines)
        same &= lines == pageLines;
    if (same)
        return SettingsOfPage;

    QMessageBox box(QMessageBox::Question, QObject::tr("Add Step"),
                    ownLines.size() > 1 ? QObject::tr("Which camera angles, size and frame should the assemblies of the added steps have?")
                                        : QObject::tr("Which camera angles, size and frame should the assembly of the added step have?"),
                    QMessageBox::Cancel, gui);
    QPushButton *page = box.addButton(QObject::tr("Same as on This Page"), QMessageBox::YesRole);
    QPushButton *own  = box.addButton(QObject::tr("Keep Current Settings"), QMessageBox::NoRole);
    box.setDefaultButton(page);
    box.exec();
    return box.clickedButton() == page ? SettingsOfPage : box.clickedButton() == own ? OwnSettings : CancelAdding;
}

/*
 * Set these lines for the step between two lines, returns the number of lines that were added.
 * The lines are inserted before the first part and before everything that belongs to it.
 */
int setGroupStepLines(const QString &modelName, int first, int last, const QStringList &newLines)
{
    static const QRegularExpression setting("^\\s*0\\s+!?LPUB\\s+MULTI_STEP\\s+ASSEM\\s+(CAMERA_ANGLES|MODEL_SCALE|CAMERA_ORTHOGRAPHIC|VIEW_SECTION)\\s+LOCAL\\b");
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

bool StepCamera::isOrtho(BoolMeta &projection)
{
    return isDefined(projection) ? projection.value() : lcGetPreferences().mNativeProjection != 0;
}

bool StepCamera::hasSection(Step *step)
{
    return step && hasOwnSection(step);
}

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

    const QStringList pageLines = groupStepLines(lastStep->csiStepMeta);
    const bool group = lpub->page.relativeType == StepGroupType;
    QList<QStringList> ownLines;
    for (const QPair<int,int> &range : ranges)
        ownLines << ownStepLines(modelName, range.first, range.second);
    const AddedSettings settings = askAddedSettings(pageLines, ownLines);
    if (settings == CancelAdding)
        return;

    gui->beginMacro("AddNextSteps");
    // from bottom to top, so the lines above keep their numbers
    for (int i = 0; i < ranges.size(); i++)
        setGroupStepLines(modelName, ranges[i].first, ranges[i].second, settings == OwnSettings ? ownLines[i] : pageLines);
    Where bottom = bottomOfSteps;
    if (!group)
        bottom.lineNumber += setGroupStepLines(modelName, lastStep->topOfStep().lineNumber,
                                               lastStep->bottomOfStep().lineNumber, pageLines);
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

void StepCamera::addPrevStep(Step *firstStep, const Where &topOfSteps)
{
    if (!firstStep)
        return;

    // the previous step with parts
    static const QRegularExpression stepEnd("^\\s*0\\s+(STEP|ROTSTEP)\\b");
    static const QRegularExpression part("^\\s*[1-5]\\s");
    const QString modelName = topOfSteps.modelName;
    int first = -1, last = -1, start = 0;
    bool parts = false;
    for (int i = 0; i <= topOfSteps.lineNumber && i < lpub->ldrawFile.size(modelName); i++) {
        const QString line = lpub->ldrawFile.readLine(modelName, i);
        parts |= line.contains(part);
        if (line.contains(stepEnd)) {
            if (parts) {
                first = start;
                last  = i;
            }
            start = i + 1;
            parts = false;
        }
    }
    if (first < 0)
        return;

    const QStringList pageLines = groupStepLines(firstStep->csiStepMeta);
    const QStringList ownLines = ownStepLines(modelName, first, last);
    const AddedSettings settings = askAddedSettings(pageLines, { ownLines });
    if (settings == CancelAdding)
        return;

    gui->beginMacro("AddPrevStep");
    if (lpub->page.relativeType != StepGroupType)
        setGroupStepLines(modelName, firstStep->topOfStep().lineNumber,
                          firstStep->bottomOfStep().lineNumber, pageLines);
    const int added = setGroupStepLines(modelName, first, last, settings == OwnSettings ? ownLines : pageLines);
    // stay on the page if the page of the previous step is gone
    if (lpub->mi.addPrevMultiStep(Where(modelName, first), Where(modelName, last + added)))
        Gui::displayPageNum--;
    gui->endMacro();
}

QList<Step *> StepCamera::stepsOf(Steps *group)
{
    QList<Step *> steps;
    for (AbstractStepsElement *element : group->list) {
        Range *range = dynamic_cast<Range *>(element);
        if (!range)
            continue;
        for (AbstractRangeElement *rangeElement : range->list)
            if (Step *step = dynamic_cast<Step *>(rangeElement))
                steps << step;
    }
    return steps;
}

QList<Step *> StepCamera::groupSteps()
{
    return lpub->page.relativeType == StepGroupType ? stepsOf(&lpub->page) : QList<Step *>();
}

QList<Step *> StepCamera::groupSteps(Step *step)
{
    Callout *callout = step && step->calledOut ? step->callout() : nullptr;
    return callout && callout->joined ? stepsOf(callout) : groupSteps();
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
    const QList<Step *> steps = groupSteps(step);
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
    const QList<Step *> steps = groupSteps(step);
    for (int i = steps.size() - 1; i > steps.indexOf(step); i--)
        setStep(steps[i], data);
}

void StepCamera::setStepsBefore(Step *step, const CameraAnglesData &data)
{
    const QList<Step *> steps = groupSteps(step);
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

void StepCamera::setView(CsiItem *item, const CameraAnglesData *angles, const QStringList *section)
{
    Step *step = item->step;
    const bool group = groupSteps(step).contains(step);
    const Scope scope = angles && group ? askScope(step, *angles) : OnlyThisStep;
    if (scope == Cancelled)
        return;

    gui->beginMacro("AssemblyView");
    if (scope == AllSteps)
        setStepsAfter(step, *angles);

    // a line that is added or removed moves the lines below: first the one that is further down
    const bool sectionFirst = section && hasOwnSection(step) &&
                              step->csiStepMeta.viewSection.here().lineNumber > step->csiStepMeta.cameraAngles.here().lineNumber;
    if (sectionFirst)
        setSection(step, *section);
    if (angles && !sameAngles(step->csiStepMeta.cameraAngles.value(), *angles)) {
        if (group)
            setStep(step, *angles);
        else
            item->storeCameraAngles(withAngles(step, *angles));
    }
    if (section && !sectionFirst)
        setSection(step, *section);

    if (scope == AllSteps)
        setStepsBefore(step, *angles);
    gui->endMacro();
}

void StepCamera::addToMenu(QMenu &menu, CsiItem *item)
{
    if (!item->step)
        return;
    QAction *copy = menu.addAction(QIcon(":/resources/copy.png"), QObject::tr("Copy Camera Angles"));
    copy->setStatusTip(QObject::tr("Copy the camera angles of this assembly, to use them for another one"));
    copy->setProperty(CameraProperty, int(CopyAngles));
    if (copied) {
        QAction *paste = menu.addAction(QIcon(":/resources/paste.png"), QObject::tr("Paste Camera Angles (%1, %2)")
                                        .arg(double(copiedAngles.angles[0])).arg(double(copiedAngles.angles[1])));
        paste->setStatusTip(QObject::tr("Use the copied camera angles for this assembly"));
        paste->setProperty(CameraProperty, int(PasteAngles));
    }

    Step *step = item->step;
    const bool individual = hasProjection(step);
    const bool ortho = isOrtho(step->csiStepMeta.isOrtho);
    const QString names[2] = { QObject::tr("Perspective"), QObject::tr("Orthographic") };
    QMenu *projection = menu.addMenu(QObject::tr("Camera Projection"));
    projection->setEnabled(Preferences::preferredRenderer == RENDERER_NATIVE);
    const auto add = [projection] (const QString &text, int type, bool checked, const QString &tip) {
        QAction *action = projection->addAction(text);
        action->setCheckable(true);
        action->setChecked(checked);
        action->setStatusTip(tip);
        action->setProperty(CameraProperty, type);
    };
    add(individual ? QObject::tr("Default") : QObject::tr("Default (%1)").arg(names[ortho]), DefaultProjection, !individual,
        QObject::tr("Use the same projection as the other steps, it is set in the preferences"));
    add(names[0], Perspective, individual && !ortho, QObject::tr("Show this step in perspective: distant parts are smaller"));
    add(names[1], Orthographic, individual && ortho, QObject::tr("Show this step without perspective: parallel edges stay parallel"));

    if (hasOwnSection(step)) {
        QAction *whole = menu.addAction(QIcon(":/resources/scale.png"), QObject::tr("Show Whole Assembly"));
        whole->setStatusTip(QObject::tr("This image shows only a section of the assembly, show the complete assembly again"));
        whole->setProperty(CameraProperty, int(WholeAssembly));
    }

    const QList<Step *> steps = groupSteps(step);
    bool different = false;
    for (Step *other : steps)
        different |= isOrtho(other->csiStepMeta.isOrtho) != ortho;
    if (steps.contains(step) && different) {
        projection->addSeparator();
        QAction *all = projection->addAction(QObject::tr("Use for All Steps of This Group"));
        all->setStatusTip(QObject::tr("Use the projection of this step for all steps of the step group"));
        all->setProperty(CameraProperty, int(GroupProjection));
    }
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
    } else if (type == WholeAssembly) {
        const QStringList none;
        setView(item, nullptr, &none);
    } else if (type == GroupProjection) {
        const bool individual = hasProjection(step), ortho = isOrtho(step->csiStepMeta.isOrtho);
        const QList<Step *> steps = groupSteps(step);
        gui->beginMacro("CameraProjection");
        for (int i = steps.size() - 1; i >= 0; i--)     // the lines above keep their numbers
            setProjection(steps[i], individual, ortho);
        gui->endMacro();
    } else if (type != PasteAngles) {
        const bool individual = type != DefaultProjection;
        if (individual == hasProjection(step) && (!individual || step->csiStepMeta.isOrtho.value() == (type == Orthographic)))
            return true;
        gui->beginMacro("CameraProjection");
        setProjection(step, individual, type == Orthographic);
        gui->endMacro();
    } else if (groupSteps(step).contains(step)) {
        setGroupStep(step, copiedAngles);
    } else if (!sameAngles(step->csiStepMeta.cameraAngles.value(), copiedAngles)) {
        item->storeCameraAngles(withAngles(step, copiedAngles));
    }
    return true;
}
