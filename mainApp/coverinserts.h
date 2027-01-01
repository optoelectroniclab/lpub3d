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
 * Pictures and text boxes that the user adds to a cover page with its menu.
 * They are placed where the menu was opened:
 *
 *   0 !LPUB INSERT PICTURE "./photo.jpg" SCALE 0.25 OFFSET 0.6 0.7
 *   0 !LPUB INSERT TEXT "text" "font" "color" OFFSET 0.1 0.8
 *
 ***************************************************************************/

#ifndef COVERINSERTS_H
#define COVERINSERTS_H

#include <QPointF>
#include <QSizeF>
#include <QString>

class Page;
class QAction;
class QMenu;

namespace CoverInserts
{
    /* dialog to select an image file, empty if cancelled. Files next to the model get a relative path. */
    QString selectPicture(const QString &current = QString());

    /* the scale that makes the picture as large as possible in this area, 0 if it cannot be loaded */
    double scaleToFit(const QString &picture, const QSizeF &area);

    /* add the commands to a menu on a cover page */
    void addToMenu(QMenu &menu, Page *page);

    /* returns true if the action was one of these commands */
    bool trigger(QAction *action, Page *page, const QPointF &scenePos);
}

#endif // COVERINSERTS_H
