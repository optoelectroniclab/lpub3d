/****************************************************************************
 *
 * Building steps of several submodels on one page: the steps of a submodel are shown in a callout
 * on the page of another model that does not use the submodel there:
 *
 *   0 !LPUB CALLOUT BEGIN
 *   0 !LPUB SUBMODEL_PAGES "trailer.ldr"
 *   0 !LPUB CALLOUT END
 *
 * The submodel has no pages of its own then. The lines are changed by SubmodelPages::joinSubmodels
 * and SubmodelPages::separateSubmodels, the functions here also display the result.
 *
 * This file is part of LPub3D. It is distributed under the terms of the GNU Public Licence (GPL)
 * version 3, see the file LICENSE.GPL.
 *
 ***************************************************************************/

#ifndef JOINEDPAGES_H
#define JOINEDPAGES_H

#include <QList>
#include <QPair>
#include <QString>

class Callout;
class QGraphicsScene;
class Where;

namespace JoinedPages
{
    /* Show the steps of the submodels (name, mirrored) on the page with the lines top..bottom.
     * All steps get the same scale, it is reduced if they do not fit. Returns false and the reason if not possible. */
    bool join(const QString &modelName, int top, int bottom,
              const QList<QPair<QString, bool>> &submodels, QString &error);

    /* Give the submodels on the page with these lines pages of their own again. False if there are none. */
    bool separate(const QString &modelName, int top, int bottom);

    /* the same for the submodel of one callout */
    bool separate(Callout *callout);

    /* All steps on the page in the same scale, as large as possible. The groups are centred together. */
    void autoSize();

    /* the page has several groups of steps */
    bool hasJoined(QGraphicsScene *scene);

    /*
     * The steps in the callout look like those of the step group of the page: no border and background, and the same
     * numbers, distances and separators. What is set between CALLOUT BEGIN and here is not changed.
     */
    void useGroupStyle(Callout *callout, const Where &here);

    /* true if the callout shows a submodel that is not used in its step */
    bool isJoined(Callout *callout);
}

#endif // JOINEDPAGES_H
