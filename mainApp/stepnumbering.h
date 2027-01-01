/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

/****************************************************************************
 *
 * The number that is shown for a step can be set, the following steps of the
 * model continue from there:
 *
 *   0 !LPUB SET_STEP_NUMBER LOCAL <number>
 *
 * The line belongs to the step that it is in. Only the shown number changes,
 * the steps are still counted from the first one (Step::stepNumber.number).
 * With continuous step numbers the steps of the following models continue too.
 *
 ***************************************************************************/

#ifndef STEPNUMBERING_H
#define STEPNUMBERING_H

#include <QString>

class QAction;
class QMenu;
class Step;

namespace StepNumbering
{
    /* the number in a line with this setting, -1 for other lines */
    int numberInLine(const QString &line);

    /* the number of this step is set, and not counted */
    bool isSet(Step *step);

    /* set the number of a step, or count it again if the number is negative */
    void setNumber(Step *step, int number);

    /* the actions for the menu of a step number */
    void addToMenu(QMenu &menu, Step *step);

    /* returns true if the action was created by addToMenu, and performs it */
    bool trigger(QAction *action, Step *step);
}

#endif // STEPNUMBERING_H
