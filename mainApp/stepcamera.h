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
 * Camera angles of the assembly images: copy and paste them, and change them
 * for all steps of a step group.
 *
 * The projection can be set for every step, also in step groups and callouts:
 *
 *   0 !LPUB ASSEM CAMERA_ORTHOGRAPHIC LOCAL <TRUE|FALSE>
 *   0 !LPUB MULTI_STEP ASSEM ... , 0 !LPUB CALLOUT ASSEM ...
 *
 * Without this line it is the projection of the preferences. Native renderer only.
 *
 ***************************************************************************/

#ifndef STEPCAMERA_H
#define STEPCAMERA_H

#include <QList>
#include <QStringList>

#include "metatypes.h"
#include "where.h"

class BoolMeta;
class CsiItem;
class QAction;
class QMenu;
class Step;
class Steps;

namespace StepCamera
{
    enum Scope { Cancelled, OnlyThisStep, AllSteps };

    /* true for orthographic: the projection of the step, or of the preferences if the step has none */
    bool isOrtho(BoolMeta &projection);

    /* all steps of a step group or a callout, from first to last */
    QList<Step *> stepsOf(Steps *group);

    /* the steps of the step group on the page, from first to last. Empty if there is no step group. */
    QList<Step *> groupSteps();

    /* the steps of the group with this step, also if it is a submodel next to the step group of the page */
    QList<Step *> groupSteps(Step *step);

    /* the step of the step group that starts at this line, or nullptr */
    Step *groupStep(const Where &topOfStep);

    /* ask if the angles are also for the other steps of the group. Does not ask if there is nothing to choose. */
    Scope askScope(Step *step, const CameraAnglesData &data);

    /*
     * Set the angles of the steps of the group before or after a step. Lines are added, so when the
     * step itself is changed too: first the steps after it, then the step, then the steps before it.
     */
    void setStepsAfter(Step *step, const CameraAnglesData &data);
    void setStepsBefore(Step *step, const CameraAnglesData &data);

    /* set the angles of a step of a step group, and of the other steps if the user wants that */
    void setGroupStep(Step *step, const CameraAnglesData &data);

    /*
     * The 3D view on the page: set the angles of an assembly image (nullptr: keep them), and the section
     * of the assembly that it shows (nullptr: keep it, empty list: show the complete assembly).
     * See viewsection.h. In a step group the angles are also for the other steps, if the user wants that.
     */
    void setView(CsiItem *item, const CameraAnglesData *angles, const QStringList *section);

    /* the image of this step shows a section of the assembly that is set for this step */
    bool hasSection(Step *step);

    /*
     * Add the next steps or the previous step to the page. Asks if the added assemblies keep their angles,
     * size and frame, or if they get those of the last (first) step of the page.
     * The assembly image of a single step that becomes a step group is not changed.
     */
    void addNextSteps(Step *lastStep, const Where &topOfSteps, const Where &bottomOfSteps, int count);
    void addPrevStep(Step *firstStep, const Where &topOfSteps);

    /* add the actions to copy and paste the angles, and to set the projection, to the menu of an assembly */
    void addToMenu(QMenu &menu, CsiItem *item);

    /* returns true if the action was created by addToMenu, and performs it */
    bool trigger(QAction *action, CsiItem *item);
}

#endif // STEPCAMERA_H
