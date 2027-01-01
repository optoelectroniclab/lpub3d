/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "stepnumbering.h"

#include <QAction>
#include <QInputDialog>
#include <QMenu>
#include <QRegularExpression>

#include "lpub.h"
#include "step.h"

namespace
{

const char NumberProperty[] = "stepNumbering";

enum NumberAction { SetNumber = 1, CountNumber };

const int MaximumNumber = 10000;

/* the line with the number in this step, -1 if there is none */
int numberLine(Step *step)
{
    const Where top = step->topOfStep(), bottom = step->bottomOfStep();
    const int last = qMin(bottom.lineNumber, lpub->ldrawFile.size(top.modelName) - 1);
    // the last one is used
    for (int i = last; i >= qMax(0, top.lineNumber); i--)
        if (StepNumbering::numberInLine(lpub->ldrawFile.readLine(top.modelName, i)) >= 0)
            return i;
    return -1;
}

} // namespace

int StepNumbering::numberInLine(const QString &line)
{
    static const QRegularExpression setting("^\\s*0\\s+!?LPUB\\s+SET_STEP_NUMBER\\s+(?:(?:LOCAL|GLOBAL)\\s+)?(\\d+)\\s*$");
    const QRegularExpressionMatch match = setting.match(line);
    return match.hasMatch() ? match.captured(1).toInt() : -1;
}

bool StepNumbering::isSet(Step *step)
{
    return step && numberLine(step) >= 0;
}

void StepNumbering::setNumber(Step *step, int number)
{
    const int line = numberLine(step);
    const Where top = step->topOfStep(), bottom = step->bottomOfStep();
    if (line < 0 && number < 0)
        return;

    IntMeta meta = lpub->page.meta.LPub.setStepNumber;
    meta.setValue(number);
    gui->beginMacro("StepNumber");
    if (line < 0) {
        lpub->mi.setMetaTopOf(top, bottom, &meta, 1/*append*/, true/*local*/, false/*askLocal*/);
    } else if (number < 0) {
        gui->deleteLine(Where(top.modelName, line));
    } else {
        gui->replaceLine(Where(top.modelName, line), meta.format(true/*local*/, false/*global*/));
    }
    gui->endMacro();
}

void StepNumbering::addToMenu(QMenu &menu, Step *step)
{
    if (!step)
        return;
    QAction *set = menu.addAction(QObject::tr("Set Step Number..."));
    set->setStatusTip(QObject::tr("Change the number of this step, the following steps continue from there"));
    set->setProperty(NumberProperty, int(SetNumber));
    if (isSet(step)) {
        QAction *count = menu.addAction(QObject::tr("Automatic Step Number"));
        count->setStatusTip(QObject::tr("Remove the number that was set for this step, it continues from the previous step"));
        count->setProperty(NumberProperty, int(CountNumber));
    }
}

bool StepNumbering::trigger(QAction *action, Step *step)
{
    const int type = action ? action->property(NumberProperty).toInt() : 0;
    if (!type)
        return false;
    if (type == CountNumber) {
        setNumber(step, -1);
        return true;
    }
    bool ok = false;
    const int shown = step->stepNumber.shown();
    const int number = QInputDialog::getInt(gui, QObject::tr("Step Number"),
                                            QObject::tr("Number of this step, the following steps continue from there:"),
                                            shown, 0, MaximumNumber, 1, &ok);
    if (ok && number != shown)
        setNumber(step, number);
    return true;
}
