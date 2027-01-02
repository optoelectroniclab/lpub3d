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
 * Pages that are not exported or printed:
 *
 *   0 !LPUB HIDE_PAGE
 *
 * The line is on the page that it hides. The page stays in the document and
 * the model does not change, unlike with NOSTEP. Hidden pages and their steps
 * are not counted, so the numbers on the other pages have no gaps. A hidden
 * page has the numbers that it would get.
 *
 ***************************************************************************/

#ifndef HIDDENPAGES_H
#define HIDDENPAGES_H

#include <QList>
#include <QSet>

class PageStructure;
class QAction;
class QMenu;

namespace HiddenPages
{
    /* true if the page with this number is hidden. Pages that are not counted yet are not. */
    bool isHidden(int page);

    /* add the command for the displayed page to a menu */
    void addToMenu(QMenu &menu);

    /* returns true if the action was created by addToMenu, and performs it */
    bool trigger(QAction *action);

    /* show on the displayed page that it is hidden, called when the pages are counted */
    void updateMark();

    /* the number on the displayed page, pageNumber counts the hidden pages too */
    int shownNumber(int pageNumber);

    /* called when a page is added to the page structure, the steps of a hidden page are not counted */
    void pageCounted(int &stepNumberOffset);

    /* the steps of the model that are not counted before this page, index in the pages of the structure */
    int uncountedSteps(const PageStructure &structure, int index);

    /*
     * The hidden pages during an export. Create it when the pages are counted for the export,
     * the list of the pages is not complete while a page is drawn.
     */
    class Export
    {
    public:
        Export();
        Export(const Export &) = delete;
        Export &operator=(const Export &) = delete;

        /* false for all pages if only the current page is exported */
        bool skips(int page) const { return mSkipped.contains(page); }

        void removeFrom(QList<int> &pages) const;

        /* limit the range to pages that are exported, false if there are none */
        bool limit(int &first, int &last) const;

        static void showNothingLeft();

    private:
        QSet<int> mSkipped;
    };
}

#endif // HIDDENPAGES_H
