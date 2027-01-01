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
 * The complete model as the image of the front cover page:
 *
 *   0 !LPUB INSERT COVER_PAGE FRONT
 *   0 !LPUB PAGE DOCUMENT_COVER_IMAGE FILE LOCAL "MODEL"
 *   0 !LPUB PAGE DOCUMENT_COVER_IMAGE DISPLAY LOCAL TRUE
 *   0 STEP
 *
 * The model is rendered like an assembly, so the image is always up to date.
 * It fills the page with SCALE 1. The camera angles are those of the assembly,
 * they can be set for this page with ASSEM CAMERA_ANGLES LOCAL.
 *
 ***************************************************************************/

#ifndef COVERMODEL_H
#define COVERMODEL_H

#include <QString>
#include <QStringList>

class Page;
class QAction;
class QMenu;
class SubModel;

namespace CoverModel
{
    /* true if the file name of the cover image stands for the complete model */
    bool isModel(const QString &imageFile);

    /* the file with the rendered image, empty if this failed */
    QString render(Page *page);

    /* the model while it is rendered, otherwise nullptr. It belongs to no step. */
    const SubModel *rendered();

    /* the lines after INSERT COVER_PAGE that show the model */
    QStringList lines();

    /* add the command to the menu of a front cover page without an image */
    void addToMenu(QMenu &menu, Page *page);

    /* returns true if the action was the command above */
    bool trigger(QAction *action, Page *page);
}

#endif // COVERMODEL_H
