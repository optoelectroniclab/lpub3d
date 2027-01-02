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
 * Shows and changes how submodels are displayed in the step that uses them:
 * without marking, outlined, as inset with an arrow or with their building
 * steps in a callout.
 *
 ***************************************************************************/

#ifndef SUBMODELUSAGE_H
#define SUBMODELUSAGE_H

#include <QCryptographicHash>
#include <QImage>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "submodelpages.h"

class FloatPairMeta;
class Meta;
class QAction;
class QGraphicsItem;
class QMenu;
class Step;

/* Images that show the visible area of some parts, see ImageOutline::mask */

namespace SubmodelRender
{
    /*
     * Returns an LDraw line with another colour. Submodels are written to the temporary folder with
     * all their parts in this colour, the names of the files start with prefix. The hash is updated
     * with the content of the files.
     */
    QString colouredLine(const QString &line, int colour, const QString &prefix,
                         QCryptographicHash &hash, QSet<QString> &written);

    /* Render the lines and return the area of the parts with ImageOutline::HighlightedColour */
    QImage mask(Step *step, const QString &addLine, const QStringList &parts, const QString &modelName,
                FloatPairMeta &cameraAngles, const Meta &meta, int nType);
}

namespace SubmodelUsages
{
    /* text for the user */
    QString name(SubmodelUse use);
    QString title(const QString &submodel);

    /* all models of the loaded file that may have pages */
    QStringList models();

    /* change how the submodels are displayed, one undo step */
    void setUse(QList<SubmodelUsage> usages, SubmodelUse use);

    /* display the page with the given line */
    void gotoLine(const QString &modelName, int lineNumber);

    /*
     * The numbers of the pages change when pages are moved or replaced by callouts. Call keepPage before such a
     * change to display the page with the same parts again. showKeptPage is called when the pages are counted.
     */
    void keepPage();

    /* change lines of the models in one undo step and show the same page again, false without changes */
    bool applyEdits(const QList<LineEdit> &edits, const QString &name);
    void showKeptPage();

    /* adds a submenu for every submodel used in the lines top..bottom (bottom included) of a model */
    void addToMenu(QMenu &menu, const QString &modelName, int top, int bottom);

    /*
     * Images of complete submodels in step groups are moved to the free place on the page that is nearest to
     * their step, unless their position is defined in the model file.
     */
    void placePreviews(QGraphicsItem *page);

    /* hide the image of the complete submodel at its first step */
    void hidePreview(const QString &modelName);

    /* adds a submenu to show an image of the complete submodel where its building steps start */
    void addPreviewToMenu(QMenu &menu, const QString &modelName);

    /* adds the selection of the display for the given uses of one submodel */
    void addActions(QMenu &menu, const QList<SubmodelUsage> &usages);

    /* returns true if the action was created by the functions above, and performs it */
    bool trigger(QAction *action);
}

#endif // SUBMODELUSAGE_H
