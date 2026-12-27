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
 * Objects on a page are placed relative to each other, so moving one of them
 * can move others. An object with a locked position (LOCKED x y at the end of
 * its PLACEMENT command) stays at this position of the page. Objects that are
 * placed relative to it follow, all others are placed as if it was not locked.
 *
 * To keep the other objects at their positions only once, an object is dragged
 * with the Ctrl key. The offsets of the others are then corrected, nothing is locked.
 *
 ***************************************************************************/

#ifndef POSITIONLOCK_H
#define POSITIONLOCK_H

#include <functional>

class Placement;
class QAction;
class QGraphicsItem;
class QGraphicsScene;
class QPointF;
class QMenu;
class Step;

namespace PositionLock
{
    /*
     * Move the locked parts of a step, and what is placed relative to them, when the step is placed.
     * csi is the placement of the assembly, x and y the position of the step on the page.
     */
    void apply(Step *step, Placement *csi, int x, int y);

    /* Move a single object if its position is locked. x and y are the origin of its location. */
    void apply(Placement *placement, int x, int y);

    /*
     * Call release, which ends dragging the item with the mouse and stores its new position, and
     * change the offsets of the other objects so that they stay where they are. This is one undo step.
     */
    void dragWithoutOthers(QGraphicsScene *scene, QGraphicsItem *item, const std::function<void()> &release);

    /* change the offset of an object so that it moves by this many pixels, only for this step */
    void move(QGraphicsItem *item, const QPointF &distance);

    /* locked objects of the page can not be dragged or resized with the mouse */
    void updateItems(QGraphicsScene *scene);

    /* add the action to lock or unlock an object to its context menu */
    void addToMenu(QMenu &menu, QGraphicsItem *item);

    /* add the actions to lock or unlock all objects to the menu of the page */
    void addPageActions(QMenu &menu, QGraphicsScene *scene);

    /* returns true if the action was created by the functions above, and performs it */
    bool trigger(QAction *action);
}

#endif // POSITIONLOCK_H
