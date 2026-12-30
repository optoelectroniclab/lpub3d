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
 * Main color of the model file. Parts with the LDraw color 16 have the color of
 * the model they are used in. The first model of the file is not used in
 * another one, its parts get the color of this line at its top:
 *
 *   0 !LPUB MAIN_COLOR GLOBAL <LDraw color code>
 *
 * Without this line they have the color 16 of LDConfig.ldr, a pale yellow.
 *
 ***************************************************************************/

#ifndef MAINCOLOR_H
#define MAINCOLOR_H

#include <QString>
#include <QStringList>

class QMenu;

namespace MainColor
{
    /* the color code of the file, "16" if it is not set */
    QString code();

    /* a line that uses the first model with the main color, empty if it is not set */
    QString addLine();

    /* the color of the model that is used by this line, "16" if the line is not complete */
    QString codeOf(const QString &addLine);

    /* the lines of a model with this color instead of color 16 */
    QStringList colored(const QStringList &lines, const QString &colorCode);

    /* create the actions, so that they can be found by name */
    void createActions();

    /* add the actions to the menu of the page or to the main menu */
    void addToMenu(QMenu *menu);
}

#endif // MAINCOLOR_H
