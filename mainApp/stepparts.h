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
 * Move the parts that are selected in the 3D viewer, or all parts of a page, to
 * another step. This moves the lines in the model file. A step that has no parts
 * anymore is removed.
 *
 ***************************************************************************/

#ifndef STEPPARTS_H
#define STEPPARTS_H

class QMenu;

namespace StepParts
{
    /* create the actions, so that they can be found by name */
    void createActions();

    /* add the actions to the menu of the 3D viewer, enabled if they are possible for the selected parts */
    void addToMenu(QMenu *menu);

    /* add the actions that move all parts of the page to the menu of the page, enabled if they are possible */
    void addPageToMenu(QMenu *menu);
}

#endif // STEPPARTS_H
