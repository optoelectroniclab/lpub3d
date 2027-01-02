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
 * Page overview window.
 *
 * Shows previews of all pages in a tree of models and submodels in reading
 * order. Pages and submodels can be moved with drag and drop, the steps of
 * several pages can be merged on one page.
 *
 ***************************************************************************/

#ifndef PAGEOVERVIEW_H
#define PAGEOVERVIEW_H

#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QTreeWidget>
#include <QWidget>

#include "submodelpages.h"

class QAction;
class QLabel;
class QPushButton;

/* Tree with drag and drop that is handled by the overview */

class PageTree : public QTreeWidget
{
    Q_OBJECT

public:
    explicit PageTree(QWidget *parent = nullptr);

signals:
    // index: position in the children of the model item, onto: page item that the pages were dropped on
    void dropped(QTreeWidgetItem *model, int index, QTreeWidgetItem *onto);
    void deletePressed();

protected:
    void dropEvent(QDropEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;

private:
    bool dropPosition(QDropEvent *event, QTreeWidgetItem *&model, int &index, QTreeWidgetItem *&onto) const;
};

class PageOverview : public QWidget
{
    Q_OBJECT

public:
    explicit PageOverview(QWidget *parent = nullptr);

public slots:
    // the pages were counted or the file was closed
    void scheduleUpdate();
    void createPreviews(bool all = false);

    void submodelsFirst();
    void defaultOrder();
    void mergePages();
    void splitPage();
    // pages with their parts, a submodel is ignored instead
    void deleteSelection();
    void hideSelection(bool hide);

#ifdef GUITEST
    // select the pages with the given numbers, e.g. "3 4 5"
    void selectPages(const QString &numbers);
    // move the selected items before the item with this page
    void moveSelectionTo(int pageNumber);
    QString treeText() const;
    QString modelLines(const QString &modelName) const;
#endif

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void refresh();
    void updateActions();
    void showContextMenu(const QPoint &position);
    void dropItems(QTreeWidgetItem *model, int index, QTreeWidgetItem *onto);

private:
    enum ItemType { ModelItem = QTreeWidgetItem::UserType, PageItem };
    enum { IndexRole = Qt::UserRole };      // index in the page structure

    const PageStructure::Page  &page(const QTreeWidgetItem *item) const;
    const PageStructure::Model &model(const QTreeWidgetItem *item) const;

    QList<QTreeWidgetItem *> selectedPages() const;     // in reading order, of one model
    QList<QTreeWidgetItem *> selectedSubmodels() const; // also those of the selected pages
    QString    modelText(int index) const;
    QString    pageText(int index) const;
    QByteArray previewKey(int index, bool exact) const;
    QByteArray contentHash(const QString &modelName, QSet<QString> &visited) const;
    void       storePreview(int index, const QImage &image);
    void       updatePreviews();
    // pages of several models: the page that gets the steps of the other submodels
    bool       joinSelection(QTreeWidgetItem *&target, QList<QPair<QString, bool>> &submodels) const;
    void       joinSubmodels(const QTreeWidgetItem *target, const QList<QPair<QString, bool>> &submodels);
    bool       applyEdits(const QList<LineEdit> &edits, const QString &name);
    QList<PageStructure::Page> pagesToHide() const;
    void       placeAt(QTreeWidgetItem *model, int index, const QList<QTreeWidgetItem *> &submodels);
    int        targetLine(QTreeWidgetItem *model, int index) const;
    void       mergeRange(const QString &modelName, int top, int bottom);

    PageTree      *mTree;
    QLabel        *mInfo;
    QPushButton   *mPreviewButton;
    QAction       *mSubmodelsFirst;
    QAction       *mDefaultOrder;
    QAction       *mMerge;
    QAction       *mSplit;
    QAction       *mDelete;
    QAction       *mHide;
    QAction       *mAutoPreviews;

    PageStructure  mStructure;
    QStringList    mTreeTexts;
    QHash<QByteArray, QPixmap> mPreviews;       // by the exact content of the page
    QHash<QByteArray, QPixmap> mOldPreviews;    // by the lines of the page, may be outdated
    QString        mFile;
    bool           mUpdatePending = false;
    bool           mCreating      = false;
    bool           mCancelled     = false;      // do not create previews of this file automatically
};

#endif // PAGEOVERVIEW_H
