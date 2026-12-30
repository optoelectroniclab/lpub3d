/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "stepparts.h"

#include <algorithm>

#include <QAction>
#include <QMenu>

#include "lc_global.h"
#include "lc_mainwindow.h"
#include "lc_model.h"
#include "piece.h"
#include "pieceinf.h"
#include "project.h"

#include "lpub.h"
#include "ranges.h"
#include "range.h"
#include "step.h"
#include "partmarks.h"

namespace
{

enum Target { PreviousStep, NextStep, NewStep, NumTargets };

// frame, moved aside
QAction *markActions[2] = {};

// all parts of the page to the previous or next step
QAction *pageActions[2] = {};

QAction *actions[NumTargets] = { nullptr, nullptr, nullptr };

/* lines that are moved together: a part with the lines that belong to it, or a block of lines */
struct Item
{
    int  first;
    int  last;
    int  parts    = 0;
    int  selected = 0;
    bool callout  = false;      // is moved as a whole, also if only one of its submodels is selected
};

/* the lines up to a STEP or ROTSTEP line */
struct Segment
{
    QVector<Item> items;
    int           end;          // the STEP line, or the number of lines of the model
    int  selected() const
    {
        int count = 0;
        for (const Item &item : items)
            count += item.selected > 0;
        return count;
    }
    bool hasParts() const
    {
        for (const Item &item : items)
            if (item.parts)
                return true;
        return false;
    }
};

/* lines to insert before a line */
struct Insertion
{
    int         before;
    QStringList lines;
};

struct Change
{
    QString            modelName;
    QVector<Item>      moved;
    QVector<Insertion> insertions;
    QSet<int>          removed;     // lines of steps that have no parts anymore
    QString            problem;     // why it is not possible
};

/* Blocks start with BEGIN or START and end with END. Step groups are no blocks here, they contain steps. */
int blockChange(const QStringList &words)
{
    if (words.value(0) != "0" || words.contains("MULTI_STEP"))
        return 0;
    const QString &type = words.value(1);
    if (type != "!LPUB" && type != "LPUB" && type != "PLIST" && type != "!LEOCAD" && type != "!TEXMAP")
        return 0;
    // the word is one of the first ones, later it can be a name
    for (int i = 2; i < qMin(5, int(words.size())); i++) {
        if (words[i] == "BEGIN" || words[i] == "START")
            return 1;
        if (words[i] == "END")
            return -1;
    }
    return 0;
}

QVector<Segment> findSegments(const QStringList &lines, const QSet<int> &selectedLines)
{
    static const QRegularExpression space("\\s+");
    QVector<Segment> segments;
    Segment segment;
    int depth = 0;
    int prefix = -1;    // first line of the group information of the next part
    Item block;

    for (int i = 0; i < lines.size(); i++) {
        const QStringList words = lines[i].split(space, Qt::SkipEmptyParts);
        const bool part = words.value(0) == "1";
        const bool step = words.value(0) == "0" && (words.value(1) == "STEP" || words.value(1) == "ROTSTEP");

        if (step) {
            if (depth) // a block that contains a STEP can not be moved, its parts can not either
                block.selected = block.parts = 0;
            segment.end = i;
            segments << segment;
            segment = Segment();
            depth = 0;
            prefix = -1;
            continue;
        }

        const int change = blockChange(words);
        if (change > 0) {
            if (depth++ == 0) {
                block = Item();
                block.first = prefix < 0 ? i : prefix;
                block.callout = words.value(2) == "CALLOUT";
                prefix = -1;
            }
        } else if (depth) {
            if (part) {
                block.parts++;
                block.selected += selectedLines.contains(i);
            }
            if (change < 0 && --depth == 0) {
                block.last = i;
                segment.items << block;
            }
        } else if (part) {
            Item item;
            item.first    = prefix < 0 ? i : prefix;
            item.last     = i;
            item.parts    = 1;
            item.selected = selectedLines.contains(i);
            segment.items << item;
            prefix = -1;
        } else if (words.value(0) == "0" && words.value(1) == "MLCAD" && words.value(2) == "BTG") {
            prefix = prefix < 0 ? i : prefix;
        } else if (PartMarks::isMarkLine(lines[i])) {
            prefix = prefix < 0 ? i : prefix;
        } else {
            prefix = -1;
        }
    }
    segment.end = lines.size();
    segments << segment;
    return segments;
}

/* the line after the last part of a step, or of the step itself if it has no parts */
int endOfParts(const Segment &segment)
{
    for (int i = segment.items.size() - 1; i >= 0; i--)
        if (segment.items[i].parts)
            return segment.items[i].last + 1;
    return segment.end;
}

/* lines of the model file of the parts that are selected in the 3D viewer */
QSet<int> selectedPartLines(QString &modelName)
{
    QSet<int> result;
    Step *step = lpub->currentStep;
    const Project *project = lcGetActiveProject();
    lcModel *model = gMainWindow ? gMainWindow->GetActiveModel() : nullptr;
    if (!step || !project || !model || static_cast<Options::Mt>(project->GetImageType()) != Options::CSI)
        return result;
    // a submodel that is edited in the viewer is not the model of the step
    if (model != project->GetMainModel())
        return result;

    modelName = step->topOfStep().modelName;
    const int modelIndex = gui->getSubmodelIndex(modelName);
    const bool shownStep = lpub->viewerStepKey.isEmpty() || modelIndex == lpub->viewerStepKey.section(';', 0, 0).toInt();
    if (!shownStep)
        return result;

    for (const std::unique_ptr<lcPiece> &piece : model->GetPieces()) {
        if (!piece->IsSelected())
            continue;
        // a part that was added in the viewer has no line yet, and never move another part
        const int line = PartMarks::partLine(step, piece.get());
        if (line < 0)
            return QSet<int>();
        result << line;
    }
    return result;
}

/* the selected parts, empty if one of them is not added in this step */
QVector<Where> selectedPartsOfStep()
{
    QVector<Where> result;
    QString modelName;
    const QSet<int> lines = selectedPartLines(modelName);
    for (int line : lines) {
        const Step *step = lpub->currentStep;
        if (line < step->top.lineNumber || line > step->bottom.lineNumber)
            return QVector<Where>();
        result << Where(modelName, line);
    }
    return result;
}

/* the lines of all parts that are added on the page */
QSet<int> pagePartLines(QString &modelName)
{
    QSet<int> result;
    static const QRegularExpression part("^\\s*1\\s");
    for (AbstractStepsElement *element : lpub->page.list) {
        Range *range = dynamic_cast<Range *>(element);
        if (!range)
            continue;
        for (AbstractRangeElement *rangeElement : range->list) {
            Step *step = dynamic_cast<Step *>(rangeElement);
            if (!step)
                continue;
            const Where top = step->topOfStep(), bottom = step->bottomOfStep();
            if (modelName.isEmpty())
                modelName = top.modelName;
            if (top.modelName != modelName)
                return QSet<int>();
            for (int i = top.lineNumber; i <= bottom.lineNumber && i < lpub->ldrawFile.size(modelName); i++)
                if (gui->readLine(Where(modelName, i)).contains(part))
                    result << i;
        }
    }
    return result;
}

/*
 * Lines to remove because a step has no parts anymore: its settings, they would change the next step, and its STEP
 * line. Also dividers of a step group with no step on one side, and the lines of a step group without parts.
 */
void removeEmptySteps(const QStringList &lines, const QVector<Segment> &segments, Change &change)
{
    static const QRegularExpression setting("^\\s*0\\s+(!?LPUB\\s.*\\sLOCAL(\\s|$)|!LEOCAD\\s+STEP\\s+NAME\\s)");
    static const QRegularExpression keepStep("^\\s*([2-5]\\s|0\\s+!?LPUB\\s+INSERT\\s)");
    static const QRegularExpression stepLine("^\\s*0\\s+STEP\\b");
    static const QRegularExpression groupLine("^\\s*0\\s+!?LPUB\\s+MULTI_STEP\\s+(\\S+)(\\s+GLOBAL\\b)?");
    static const QRegularExpression part("^\\s*1\\s");

    QSet<int> moved;
    for (const Item &item : change.moved)
        for (int i = item.first; i <= item.last; i++)
            moved << i;

    bool empty = false;
    int first = 0;
    for (const Segment &segment : segments) {
        bool keep = !segment.selected();
        for (const Item &item : segment.items)
            keep |= item.parts && !item.selected;
        for (int i = first; i < segment.end && !keep; i++)
            keep = lines[i].contains(keepStep);
        if (!keep) {
            empty = true;
            for (int i = first; i < segment.end; i++)
                if (!moved.contains(i) && lines[i].contains(setting) && !lines[i].contains(" GLOBAL "))
                    change.removed << i;
            if (segment.end < lines.size() && lines[segment.end].contains(stepLine))
                change.removed << segment.end;
        }
        first = segment.end + 1;
    }
    if (!empty)
        return;

    int  begin = -1, divider = -1;
    bool partsInGroup = false, partsHere = false;
    for (int i = 0; i < lines.size(); i++) {
        if (moved.contains(i))
            continue;
        if (lines[i].contains(part)) {
            partsInGroup = partsHere = true;
            continue;
        }
        const QRegularExpressionMatch match = groupLine.match(lines[i]);
        if (!match.hasMatch() || match.capturedLength(2))
            continue;
        const QString type = match.captured(1);
        if (type == QLatin1String("BEGIN")) {
            begin = i;
            divider = -1;
            partsInGroup = partsHere = false;
        } else if (type == QLatin1String("DIVIDER") && begin >= 0) {
            if (partsHere)
                divider = i;
            else
                change.removed << i;
            partsHere = false;
        } else if (type == QLatin1String("END") && begin >= 0) {
            if (!partsHere && divider >= 0)
                change.removed << divider;
            if (!partsInGroup)
                for (int line = begin; line <= i; line++) {
                    const QRegularExpressionMatch groupMatch = groupLine.match(lines[line]);
                    if (!moved.contains(line) && groupMatch.hasMatch() && !groupMatch.capturedLength(2))
                        change.removed << line;
                }
            begin = -1;
        }
    }
}

Change findChange(Target target, bool page = false)
{
    Change change;
    const QSet<int> selectedLines = page ? pagePartLines(change.modelName) : selectedPartLines(change.modelName);
    if (selectedLines.isEmpty()) {
        change.problem = page ? QObject::tr("There are no parts on this page that can be moved")
                              : QObject::tr("Select parts of the step in the 3D viewer first");
        return change;
    }

    QStringList lines;
    const int size = lpub->ldrawFile.size(change.modelName);
    for (int i = 0; i < size; i++)
        lines << gui->readLine(Where(change.modelName, i));

    QVector<Segment> segments = findSegments(lines, selectedLines);
    int found = 0;
    for (const Segment &segment : segments)
        for (const Item &item : segment.items) {
            if (!item.selected)
                continue;
            if (item.selected != item.parts && !item.callout) {
                change.problem = QObject::tr("Some of the parts belong to a group of parts that can only be moved as a whole");
                return change;
            }
            found += item.selected;
        }
    if (found != selectedLines.size()) {
        change.problem = QObject::tr("These parts can not be moved");
        return change;
    }

    auto moveItems = [&] (const Segment &segment, QStringList &moved)
    {
        for (const Item &item : segment.items)
            if (item.selected) {
                change.moved << item;
                moved << lines.mid(item.first, item.last - item.first + 1);
            }
    };

    if (target == NewStep) {
        // after the last step with a selected part
        int last = 0;
        int count = 0, others = 0;
        QStringList moved;
        for (int i = 0; i < segments.size(); i++)
            if (segments[i].selected()) {
                last = i;
                count++;
                moveItems(segments[i], moved);
            }
        for (const Item &item : segments[last].items)
            others += item.parts && !item.selected;
        if (count == 1 && !others) {
            change.problem = QObject::tr("The selected parts are already alone in their step");
            return change;
        }
        // the new step looks like the one before: same view of the assembly, parts list shown or not
        static const QRegularExpression look("^\\s*0\\s+!?LPUB\\s+(MULTI_STEP\\s+)?"
                                             "(ASSEM\\s+(CAMERA_ANGLES|MODEL_SCALE)|PLI\\s+SHOW)\\s+LOCAL\\s");
        const int first = last ? segments[last - 1].end + 1 : 0;
        QStringList settings;
        for (int i = first; i < segments[last].end; i++)
            if (look.match(lines[i]).hasMatch())
                settings << lines[i];
        moved = settings + moved;
        if (segments[last].end < size) {
            // a new step after an absolute rotation needs the same rotation
            const QString &end = lines[segments[last].end];
            moved << (end.contains("ROTSTEP") && end.contains("ABS") ? end : QString("0 STEP"));
            change.insertions << Insertion{ segments[last].end + 1, moved };
        } else {
            moved.prepend("0 STEP");
            change.insertions << Insertion{ endOfParts(segments[last]), moved };
        }
        return change;
    }

    // all steps of a page to the same step
    int firstSelected = -1, lastSelected = -1;
    for (int i = 0; i < segments.size(); i++)
        if (segments[i].selected()) {
            firstSelected = firstSelected < 0 ? i : firstSelected;
            lastSelected  = i;
        }

    for (int i = 0; i < segments.size(); i++) {
        if (!segments[i].selected())
            continue;
        // lines without parts between two STEP lines are not a step
        const int direction = target == NextStep ? 1 : -1;
        int other = (!page ? i : target == NextStep ? lastSelected : firstSelected) + direction;
        while (other >= 0 && other < segments.size() && !segments[other].hasParts())
            other += direction;
        if (other < 0 || other >= segments.size()) {
            change.problem = target == NextStep ? QObject::tr("There is no next step") : QObject::tr("There is no previous step");
            return change;
        }
        QStringList moved;
        moveItems(segments[i], moved);
        const int before = endOfParts(segments[other]);
        if (page && !change.insertions.isEmpty())
            change.insertions.last().lines << moved;
        else
            change.insertions << Insertion{ before, moved };
    }
    // several steps can move at the same time: a step that gets parts is not empty
    if (page || firstSelected == lastSelected)
        removeEmptySteps(lines, segments, change);
    return change;
}

void apply(Target target, bool page = false)
{
    if (!gui->saveBuildModification())
        return;
    const Change change = findChange(target, page);
    if (!change.problem.isEmpty()) {
        emit gui->messageSig(LOG_INFO_STATUS, change.problem);
        return;
    }

    // from bottom to top, then the lines above keep their numbers
    struct Edit { int line; const QStringList *lines; const Item *item; };
    QVector<Edit> edits;
    for (const Insertion &insertion : change.insertions)
        edits << Edit{ insertion.before, &insertion.lines, nullptr };
    for (const Item &item : change.moved)
        edits << Edit{ item.first, nullptr, &item };
    QVector<Item> removed;
    for (int line : change.removed)
        removed << Item{ line, line };
    for (const Item &item : removed)
        edits << Edit{ item.first, nullptr, &item };
    std::stable_sort(edits.begin(), edits.end(), [] (const Edit &a, const Edit &b) {
        return a.line != b.line ? a.line > b.line : a.item && !b.item;
    });

    const char *names[NumTargets] = { "MoveToPreviousStep", "MoveToNextStep", "MoveToNewStep" };
    // the page of the previous step is the one before, because this page does not exist anymore
    if (page && target == PreviousStep && Gui::displayPageNum > 1)
        Gui::displayPageNum--;
    gui->beginMacro(names[target]);
    for (const Edit &edit : edits) {
        if (edit.item) {
            for (int line = edit.item->last; line >= edit.item->first; line--)
                gui->deleteLine(Where(change.modelName, line));
            continue;
        }
        for (int i = 0; i < edit.lines->size(); i++) {
            const int line = edit.line + i;
            if (line < lpub->ldrawFile.size(change.modelName))
                gui->insertLine(Where(change.modelName, line), edit.lines->at(i));
            else
                gui->appendLine(Where(change.modelName, line - 1), edit.lines->at(i));
        }
    }
    gui->endMacro();
}

} // namespace

void StepParts::createActions()
{
    if (actions[0])
        return;
    const QString texts[NumTargets] = { QObject::tr("Move to Previous Step"), QObject::tr("Move to Next Step"),
                                        QObject::tr("Move to New Step") };
    const char *names[NumTargets] = { "movePartsPreviousStepAct", "movePartsNextStepAct", "movePartsNewStepAct" };
    for (int i = 0; i < NumTargets; i++) {
        actions[i] = new QAction(texts[i], gui);
        actions[i]->setObjectName(names[i]);
        // the page and the 3D viewer are updated, so the menu of the viewer has to be closed before
        QObject::connect(actions[i], &QAction::triggered, gui, [i] () { apply(Target(i)); }, Qt::QueuedConnection);
    }
    pageActions[0] = new QAction(QObject::tr("Move All Parts to Previous Step"), gui);
    pageActions[0]->setObjectName("movePagePreviousStepAct");
    pageActions[1] = new QAction(QObject::tr("Move All Parts to Next Step"), gui);
    pageActions[1]->setObjectName("movePageNextStepAct");
    for (int i = 0; i < 2; i++)
        QObject::connect(pageActions[i], &QAction::triggered, gui, [i] () { apply(Target(i), true); }, Qt::QueuedConnection);

    markActions[0] = new QAction(QObject::tr("Highlight with a Frame"), gui);
    markActions[0]->setObjectName("partFrameAct");
    markActions[1] = new QAction(QObject::tr("Move Aside with an Arrow..."), gui);
    markActions[1]->setObjectName("partOffsetAct");
    for (QAction *action : markActions)
        action->setCheckable(true);
    QObject::connect(markActions[0], &QAction::triggered, gui, [] () { PartMarks::toggleFrame(selectedPartsOfStep()); }, Qt::QueuedConnection);
    QObject::connect(markActions[1], &QAction::triggered, gui, [] () { PartMarks::moveAside(lpub->currentStep, selectedPartsOfStep()); }, Qt::QueuedConnection);
}

void StepParts::addToMenu(QMenu *menu)
{
    createActions();
    const QString tips[NumTargets] = {
        QObject::tr("Move the selected parts to the step before, in the model file"),
        QObject::tr("Move the selected parts to the next step, in the model file"),
        QObject::tr("Move the selected parts to a new step after this one, in the model file") };
    for (int i = 0; i < NumTargets; i++) {
        const Change change = findChange(Target(i));
        actions[i]->setEnabled(change.problem.isEmpty());
        actions[i]->setStatusTip(change.problem.isEmpty() ? tips[i] : change.problem);
        actions[i]->setToolTip(actions[i]->statusTip());
        menu->addAction(actions[i]);
    }

    const QVector<Where> parts = selectedPartsOfStep();
    bool frame = !parts.isEmpty(), offset = frame;
    for (const Where &part : parts) {
        const PartMark mark = PartMarks::read(part);
        frame  = frame && mark.frame;
        offset = offset && mark.hasOffset();
    }
    markActions[0]->setChecked(frame);
    markActions[1]->setChecked(offset);
    for (int i = 0; i < 2; i++) {
        markActions[i]->setEnabled(!parts.isEmpty());
        markActions[i]->setStatusTip(parts.isEmpty() ? QObject::tr("Select parts that are added in this step first")
                                     : i ? QObject::tr("Show the selected parts away from their place in the image of this step, and set how transparent they are in their place")
                                         : QObject::tr("Show a frame around each selected part in the image of this step"));
        markActions[i]->setToolTip(markActions[i]->statusTip());
        menu->addAction(markActions[i]);
    }
    menu->setToolTipsVisible(true);
    menu->addSeparator();
}

void StepParts::addPageToMenu(QMenu *menu)
{
    createActions();
    const QString tips[2] = {
        QObject::tr("Move all parts and submodels of this page to the step before, and remove this page"),
        QObject::tr("Move all parts and submodels of this page to the next step, and remove this page") };
    for (int i = 0; i < 2; i++) {
        const Change change = findChange(Target(i), true);
        pageActions[i]->setEnabled(change.problem.isEmpty());
        pageActions[i]->setStatusTip(change.problem.isEmpty() ? tips[i] : change.problem);
        menu->addAction(pageActions[i]);
    }
}
