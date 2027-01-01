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
 * Move a single step of a step group with the mouse: its assembly is dragged,
 * the number, the parts list and the callouts of the step follow. The other
 * steps stay where they are, and the size of the group does not change.
 *
 *   0 !LPUB MULTI_STEP STEP_OFFSET LOCAL <x> <y>
 *
 * The offset from the normal place of the step, in parts of the page size.
 *
 ***************************************************************************/

#ifndef STEPDRAG_H
#define STEPDRAG_H

#include <QList>
#include <QPair>
#include <QPoint>
#include <QPointF>

class CsiItem;
class QAction;
class QGraphicsItem;
class QMenu;
class Step;

class StepDrag
{
public:
    /* the step is in a step group, or in the steps of another submodel next to it */
    static bool isMovable(Step *step);

    /* how far this step is moved from its normal place, in pixels of the page */
    static QPoint offset(Step *step);

    /* the left button was pressed on an assembly. Nothing happens if it is not in a step group or locked. */
    void begin(CsiItem *item);

    /* the mouse was moved by this distance on the page, and on the screen. Returns true if the step moves. */
    bool move(const QPointF &distance, int screenDistance);

    /* the button was released: store the new place. The items of the page are deleted, returns false if nothing was moved. */
    bool end();

    /* the action to move the step back, for the menu of the assembly */
    static void addToMenu(QMenu &menu, CsiItem *item);

    /* returns true if the action was created by addToMenu, and performs it */
    static bool trigger(QAction *action, CsiItem *item);

private:
    static void store(Step *step, const QPointF &offset);

    Step *mStep = nullptr;
    bool  mMoved = false;
    QPointF mDistance;
    QList<QPair<QGraphicsItem *, QPointF>> mItems;  // what moves with the step, and where it was
};

#endif // STEPDRAG_H
