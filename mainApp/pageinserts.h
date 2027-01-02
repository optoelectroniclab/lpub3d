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
 * Pictures, text boxes, arrows and rectangles that the user adds to a page
 * with the menu of the page or of a step group. They are placed where the
 * menu was opened:
 *
 *   0 !LPUB INSERT PICTURE "./photo.jpg" SCALE 0.25 OFFSET 0.6 0.7
 *   0 !LPUB INSERT TEXT "text" "font" "color" OFFSET 0.1 0.8
 *   0 !LPUB INSERT SHAPE ...      see pageshapes.h
 *
 * The lines are at the end of the first step of the page.
 *
 ***************************************************************************/

#ifndef PAGEINSERTS_H
#define PAGEINSERTS_H

#include <QPointF>
#include <QSizeF>
#include <QString>

class Page;
class QAction;
class QMenu;

namespace PageInserts
{
    /* dialog to select an image file, empty if cancelled. Files next to the model get a relative path. */
    QString selectPicture(const QString &current = QString());

    /* the scale that makes the picture as large as possible in this area, 0 if it cannot be loaded */
    double scaleToFit(const QString &picture, const QSizeF &area);

    /* add the commands to the menu of an object on the page */
    void addToMenu(QMenu &menu);

    /* returns true if the action was one of these commands */
    bool trigger(QAction *action, Page *page, const QPointF &scenePos);
}

#endif // PAGEINSERTS_H
