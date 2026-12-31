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
 * Page check: finds content that is cut off at the edge of the page and
 * content that covers other content. The pages are not changed.
 *
 ***************************************************************************/

#ifndef PAGECHECK_H
#define PAGECHECK_H

#include <QDialog>
#include <QList>
#include <QRectF>
#include <QString>

class QGraphicsScene;
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;

struct PageProblem
{
    int     page;
    QString text;
    QRectF  area;       // on the page, in pixels
};

namespace PageCheck
{
/* the problems of a page that is drawn in the scene, its top left corner is at 0,0 */
QList<PageProblem> check(QGraphicsScene *scene, const QRectF &pageRect, int page);
}

/* List of the problems, a double click shows the page and marks the problem */

class PageCheckWindow : public QDialog
{
    Q_OBJECT

public:
    /* check all pages of the current file and show the result */
    static void checkAll();
    /* show problems that were found before, e.g. by an export */
    static void showProblems(const QList<PageProblem> &problems, int pages);

#ifdef GUITEST
public slots:
    QString text() const;
    void showProblem(int index);
#endif

private:
    explicit PageCheckWindow(QWidget *parent);
    void setProblems(const QList<PageProblem> &problems, int pages);
    void open(const QTreeWidgetItem *item);

    QLabel      *mInfo;
    QTreeWidget *mList;
    QList<PageProblem> mProblems;
};

#endif // PAGECHECK_H
