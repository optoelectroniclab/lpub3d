/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "pageoverview.h"

#include <QCryptographicHash>
#include <QDropEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

#include "hiddenpages.h"
#include "lpub.h"
#include "joinedpages.h"
#include "pagecount.h"
#include "submodelusage.h"

namespace {

const int  PreviewSize = 144;
const char AutoPreviewKey[] = "PageOverviewAutoPreviews";

/* Models with some edits applied, to calculate edits that depend on preceding ones */
class EditedModels : public ModelSource
{
public:
    EditedModels(const ModelSource &source, const QList<LineEdit> &edits) : mSource(source), mEdits(edits) {}
    QStringList lines(const QString &modelName) const override
    {
        QStringList result = mSource.lines(modelName);
        SubmodelPages::apply(mEdits, modelName, result);
        return result;
    }
    bool isSubmodel(const QString &modelName) const override { return mSource.isSubmodel(modelName); }

private:
    const ModelSource    &mSource;
    const QList<LineEdit> mEdits;
};

} // namespace

/****************************************************************************
 * Tree
 ***************************************************************************/

PageTree::PageTree(QWidget *parent) : QTreeWidget(parent)
{
    setColumnCount(1);
    header()->hide();
    setIconSize(QSize(PreviewSize, PreviewSize));
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::InternalMove);
    setDefaultDropAction(Qt::MoveAction);
    setExpandsOnDoubleClick(false);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setIndentation(16);
    setContextMenuPolicy(Qt::CustomContextMenu);
}

bool PageTree::dropPosition(QDropEvent *event, QTreeWidgetItem *&model, int &index, QTreeWidgetItem *&onto) const
{
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
    QTreeWidgetItem *item = itemAt(event->position().toPoint());
#else
    QTreeWidgetItem *item = itemAt(event->pos());
#endif
    onto = nullptr;
    if (!item) {                        // below the last item
        model = topLevelItem(0);
        index = model ? model->childCount() : 0;
        return model;
    }
    if (!item->parent()) {              // main model
        model = item;
        index = 0;
        return true;
    }
    model = item->parent();
    index = model->indexOfChild(item);
    switch (dropIndicatorPosition()) {
    case QAbstractItemView::BelowItem:
        if (item->childCount() && item->isExpanded()) {
            model = item;               // before the first page of the submodel
            index = 0;
        } else {
            index++;
        }
        break;
    case QAbstractItemView::OnItem:
        if (!item->childCount())
            onto = item;
        break;
    default:
        break;
    }
    return true;
}

void PageTree::dragMoveEvent(QDragMoveEvent *event)
{
    QTreeWidget::dragMoveEvent(event);  // scrolls and draws the indicator
    if (event->source() == this)
        event->accept();
}

void PageTree::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Delete && !(event->modifiers() & ~Qt::KeypadModifier))
        emit deletePressed();
    else
        QTreeWidget::keyPressEvent(event);
}

void PageTree::dropEvent(QDropEvent *event)
{
    QTreeWidgetItem *model = nullptr, *onto = nullptr;
    int index = 0;
    const bool valid = event->source() == this && dropPosition(event, model, index, onto);

    // the tree is rebuilt from the changed model, it must not move the items itself
    event->setDropAction(Qt::IgnoreAction);
    event->accept();
    setState(NoState);
    viewport()->update();
    if (valid)
        QTimer::singleShot(0, this, [=]() { emit dropped(model, index, onto); });
}

/****************************************************************************
 * Window
 ***************************************************************************/

PageOverview::PageOverview(QWidget *parent) : QWidget(parent)
{
    setObjectName("PageOverview");
    QToolBar *toolBar = new QToolBar(this);
    toolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    const auto addAction = [this, toolBar](const QString &text, const QString &tip, void (PageOverview::*slot)()) {
        QAction *action = toolBar->addAction(text);
        action->setToolTip(tip);
        action->setStatusTip(tip);
        connect(action, &QAction::triggered, this, slot);
        return action;
    };
    mSubmodelsFirst = addAction(tr("Submodels First"),
                                tr("Assemble all submodels at the beginning so that they can be used later"),
                                &PageOverview::submodelsFirst);
    mDefaultOrder   = addAction(tr("Default Order"),
                                tr("Assemble every submodel right before the step that uses it"),
                                &PageOverview::defaultOrder);
    toolBar->addSeparator();
    mMerge          = addAction(tr("Merge Pages"), tr("Put the steps of the selected pages on one page, also those of different submodels"),
                                &PageOverview::mergePages);
    mSplit          = addAction(tr("Split Page"), tr("Give every step of the selected page its own page, or every submodel if the page shows steps of several ones"),
                                &PageOverview::splitPage);

    mTree = new PageTree(this);
    mDelete = new QAction(QIcon(":/resources/deletepage.png"), tr("Delete"), this);
    mDelete->setShortcut(QKeySequence::Delete);        // shown in the menu, the tree handles the key
    mDelete->setShortcutContext(Qt::WidgetShortcut);
    mDelete->setShortcutVisibleInContextMenu(true);
    connect(mDelete, &QAction::triggered, this, &PageOverview::deleteSelection);
    mHide = new QAction(tr("Do Not Export"), this);
    mHide->setCheckable(true);
    mHide->setStatusTip(tr("Leave the selected pages out when the instructions are exported or printed, the model does not change"));
    connect(mHide, &QAction::triggered, this, &PageOverview::hideSelection);
    connect(mTree, &PageTree::deletePressed, mDelete, &QAction::trigger);
    connect(mTree, &PageTree::dropped, this, &PageOverview::dropItems);
    connect(mTree, &QTreeWidget::itemSelectionChanged, this, &PageOverview::updateActions);
    connect(mTree, &QTreeWidget::customContextMenuRequested, this, &PageOverview::showContextMenu);
    connect(mTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        while (item && item->type() == ModelItem)
            item = item->child(0);
        if (item)
            gui->cyclePageDisplay(page(item).number);
    });

    mInfo = new QLabel(this);
    mInfo->setWordWrap(true);

    mAutoPreviews = new QAction(tr("Create Previews Automatically"), this);
    mAutoPreviews->setCheckable(true);
    mAutoPreviews->setChecked(QSettings().value(QString("%1/%2").arg(SETTINGS, AutoPreviewKey), true).toBool());
    connect(mAutoPreviews, &QAction::toggled, this, [this](bool checked) {
        QSettings().setValue(QString("%1/%2").arg(SETTINGS, AutoPreviewKey), checked);
        mCancelled = false;
        scheduleUpdate();
    });

    mPreviewButton = new QPushButton(tr("Update Previews"), this);
    connect(mPreviewButton, &QPushButton::clicked, this, [this]() { createPreviews(); });

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addWidget(toolBar);
    layout->addWidget(mInfo);
    layout->addWidget(mTree);
    layout->addWidget(mPreviewButton);
    updateActions();
}

void PageOverview::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    scheduleUpdate();
}

void PageOverview::scheduleUpdate()
{
    if (mUpdatePending || mCreating)
        return;
    mUpdatePending = true;
    QTimer::singleShot(0, this, &PageOverview::refresh);
}

const PageStructure::Page &PageOverview::page(const QTreeWidgetItem *item) const
{
    return mStructure.pages()[item->data(0, IndexRole).toInt()];
}

const PageStructure::Model &PageOverview::model(const QTreeWidgetItem *item) const
{
    return mStructure.models()[item->data(0, IndexRole).toInt()];
}

QString PageOverview::modelText(int index) const
{
    const PageStructure::Model &model = mStructure.models()[index];
    QString text = SubmodelUsages::title(model.modelName);
    if (model.mirrored)
        text += tr(" (mirrored)");
    if (model.parent < 0)
        return text;

    // pages that use the submodel
    const LDrawModelSource source(&lpub->ldrawFile);
    QStringList numbers;
    for (const PageStructure::Page &page : mStructure.pages()) {
        const QList<SubmodelUsage> usages =
                SubmodelPages::usages(source, mStructure.models()[page.model].modelName, page.top, page.bottom + 1);
        for (const SubmodelUsage &usage : usages) {
            if (usage.mirrored == model.mirrored && usage.submodel.compare(model.modelName, Qt::CaseInsensitive) == 0) {
                numbers << QString::number(page.number);
                break;
            }
        }
    }
    if (!numbers.isEmpty())
        text += "\n" + (numbers.size() == 1 ? tr("used on page %1") : tr("used on pages %1")).arg(numbers.join(", "));
    return text;
}

QString PageOverview::pageText(int index) const
{
    const PageStructure::Page &page = mStructure.pages()[index];
    const QString modelName = mStructure.models()[page.model].modelName;
    const LDrawModelSource source(&lpub->ldrawFile);

    QString text = tr("Page %1").arg(page.number);
    const SubmodelPages::PageContent content = SubmodelPages::pageContent(source, modelName, page.top, page.bottom);
    const int uncounted = HiddenPages::uncountedSteps(mStructure, index);
    if (SubmodelPages::isPageHidden(source.lines(modelName), page.top, page.bottom))
        text += " - " + tr("not exported");
    if (content.coverPage)
        text += "\n" + tr("Cover page");
    else if (content.insertedPage)
        text += "\n" + tr("Inserted page");
    else if (content.steps == 1)
        text += "\n" + tr("Step %1").arg(content.firstStep - uncounted);
    else if (content.steps > 1)
        text += "\n" + tr("Steps %1 - %2").arg(content.firstStep - uncounted).arg(content.lastStep - uncounted);

    const QList<SubmodelUsage> usages = SubmodelPages::usages(source, modelName, page.top, page.bottom + 1);
    for (const JoinedSubmodel &joined : SubmodelPages::joinedSubmodels(source.lines(modelName), page.top, page.bottom))
        text += "\n" + tr("and the steps of %1").arg(SubmodelUsages::title(joined.submodel));
    for (const SubmodelUsage &usage : usages) {
        text += "\n" + tr("+ %1").arg(SubmodelUsages::title(usage.submodel));
        if (usage.count > 1)
            text += QString(" x%1").arg(usage.count);
        if (usage.use != SubmodelUsePlain)
            text += QString(" (%1)").arg(SubmodelUsages::name(usage.use).toLower());
    }
    return text;
}

void PageOverview::refresh()
{
    if (PageCount::isDrawing()) {
        QTimer::singleShot(20, this, &PageOverview::refresh);
        return;
    }
    mUpdatePending = false;
    if (!isVisible() || mCreating || !Gui::pagesReady)
        return;

    const PageStructure structure = lpub->ldrawFile.pageStructure;
    if (mFile != Gui::getCurFile() || structure.pages().isEmpty()) {
        mFile = Gui::getCurFile();
        mCancelled = false;
        mPreviews.clear();
        mOldPreviews.clear();
        mTreeTexts.clear();
        mTree->clear();
    }

    const bool sameStructure = structure == mStructure;
    mStructure = structure;
    QStringList texts;
    for (int i = 0; i < structure.models().size(); i++)
        texts << modelText(i);
    for (int i = 0; i < structure.pages().size(); i++)
        texts << pageText(i);

    if (texts != mTreeTexts || !sameStructure || !mTree->topLevelItemCount()) {
        // keep the collapsed items and the scroll position
        QSet<QString> collapsed;
        for (QTreeWidgetItemIterator it(mTree); *it; ++it)
            if ((*it)->type() == ModelItem && !(*it)->isExpanded())
                collapsed.insert((*it)->data(0, Qt::UserRole + 1).toString());
        const int scroll = mTree->verticalScrollBar()->value();

        mTreeTexts = texts;
        mTree->clear();
        const QList<PageStructure::Model> &models = structure.models();
        const QList<PageStructure::Page>  &pages  = structure.pages();

        std::function<QTreeWidgetItem *(int)> createModel = [&](int index) {
            QTreeWidgetItem *item = new QTreeWidgetItem(ModelItem);
            item->setText(0, texts[index]);
            item->setData(0, IndexRole, index);
            item->setData(0, Qt::UserRole + 1, models[index].modelName + (models[index].mirrored ? ";1" : ";0"));
            item->setFlags(models[index].parent < 0 ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled
                                                    : Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled |
                                                      Qt::ItemIsDragEnabled);
            QFont font = mTree->font();
            font.setBold(true);
            item->setFont(0, font);

            QList<int> children;
            for (int i = 0; i < models.size(); i++)
                if (models[i].parent == index)
                    children << i;
            int count = 0;
            const auto addChildren = [&]() {
                while (!children.isEmpty() && models[children.first()].afterPages <= count) {
                    QTreeWidgetItem *child = createModel(children.takeFirst());
                    if (child->childCount())
                        item->addChild(child);
                    else
                        delete child;
                }
            };
            addChildren();
            for (int i = 0; i < pages.size(); i++) {
                if (pages[i].model != index)
                    continue;
                QTreeWidgetItem *pageItem = new QTreeWidgetItem(PageItem);
                pageItem->setText(0, texts[models.size() + i]);
                pageItem->setData(0, IndexRole, i);
                item->addChild(pageItem);
                count++;
                addChildren();
            }
            return item;
        };
        if (!models.isEmpty() && !pages.isEmpty())
            mTree->addTopLevelItem(createModel(0));

        mTree->expandAll();
        for (QTreeWidgetItemIterator it(mTree); *it; ++it)
            if ((*it)->type() == ModelItem && collapsed.contains((*it)->data(0, Qt::UserRole + 1).toString()))
                (*it)->setExpanded(false);
        mTree->verticalScrollBar()->setValue(scroll);
    }

    // The displayed page is a preview without extra work
    for (int i = 0; i < mStructure.pages().size(); i++)
        if (mStructure.pages()[i].number == Gui::displayPageNum)
            storePreview(i, gui->displayedPageImage(QSize(PreviewSize, PreviewSize) * devicePixelRatioF()));

    updatePreviews();
    updateActions();

    int missing = 0;
    for (int i = 0; i < mStructure.pages().size(); i++)
        missing += !mPreviews.contains(previewKey(i, true)) && !mOldPreviews.contains(previewKey(i, false));
    if (missing && mAutoPreviews->isChecked() && !mCancelled)
        QTimer::singleShot(0, this, [this]() { createPreviews(); });
}

/****************************************************************************
 * Previews
 ***************************************************************************/

QByteArray PageOverview::contentHash(const QString &modelName, QSet<QString> &visited) const
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!visited.contains(modelName.toLower())) {
        visited.insert(modelName.toLower());
        const LDrawModelSource source(&lpub->ldrawFile);
        const QStringList lines = source.lines(modelName);
        hash.addData(lines.join('\n').toUtf8());
        for (const SubmodelUsage &usage : SubmodelPages::usages(source, modelName, 0, lines.size()))
            hash.addData(contentHash(usage.submodel, visited));
    }
    return hash.result();
}

/* exact: everything that changes the page, otherwise only the lines of the page */
QByteArray PageOverview::previewKey(int index, bool exact) const
{
    const PageStructure::Page  &page  = mStructure.pages()[index];
    const PageStructure::Model &model = mStructure.models()[page.model];
    const LDrawModelSource source(&lpub->ldrawFile);
    const QStringList lines = source.lines(model.modelName);

    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData((model.modelName + model.colour + (model.mirrored ? "1" : "0")).toUtf8());
    for (int i = page.top; i <= page.bottom && i < lines.size(); i++)
        if (!lines[i].contains(QLatin1String("HIDE_PAGE")))
            hash.addData((lines[i] + "\n").toUtf8());
    if (exact) {
        const QString top = lpub->ldrawFile.topLevelFile();
        hash.addData(source.lines(top).mid(0, SubmodelPages::firstContentLine(source, top)).join('\n').toUtf8());
        for (int i = 0; i <= page.bottom && i < lines.size(); i++)
            if (!lines[i].contains(QLatin1String("SUBMODEL_PAGES")) && !lines[i].contains(QLatin1String("MULTI_STEP")) &&
                !lines[i].contains(QLatin1String("HIDE_PAGE")))
                hash.addData((lines[i] + "\n").toUtf8());
        QSet<QString> visited;
        for (const SubmodelUsage &usage : SubmodelPages::usages(source, model.modelName, 0, page.bottom + 1))
            hash.addData(contentHash(usage.submodel, visited));
        for (const JoinedSubmodel &joined : SubmodelPages::joinedSubmodels(lines, page.top, page.bottom))
            hash.addData(contentHash(joined.submodel, visited));
    }
    return hash.result();
}

void PageOverview::storePreview(int index, const QImage &image)
{
    if (image.isNull())
        return;
    QPixmap pixmap = QPixmap::fromImage(image);
    QPainter painter(&pixmap);          // pages are often as white as the background
    painter.setPen(palette().color(QPalette::Mid));
    painter.drawRect(pixmap.rect().adjusted(0, 0, -1, -1));
    painter.end();
    pixmap.setDevicePixelRatio(devicePixelRatioF());
    mPreviews.insert(previewKey(index, true), pixmap);
    mOldPreviews.insert(previewKey(index, false), pixmap);
}

void PageOverview::updatePreviews()
{
    QPixmap empty(PreviewSize * 3 / 4, PreviewSize);
    empty.fill(palette().color(QPalette::Mid));

    int outdated = 0;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if ((*it)->type() != PageItem)
            continue;
        const int index = (*it)->data(0, IndexRole).toInt();
        QPixmap pixmap = mPreviews.value(previewKey(index, true));
        if (pixmap.isNull()) {
            outdated++;
            pixmap = mOldPreviews.value(previewKey(index, false), empty);
        }
        QIcon icon;
        icon.addPixmap(pixmap, QIcon::Normal);
        icon.addPixmap(pixmap, QIcon::Selected);
        (*it)->setIcon(0, icon);

        const bool current = page(*it).number == Gui::displayPageNum;
        (*it)->setBackground(0, current ? QBrush(palette().color(QPalette::AlternateBase)) : QBrush());
        QFont font = mTree->font();
        font.setUnderline(current);
        (*it)->setFont(0, font);
    }
    mPreviewButton->setVisible(outdated);
    mPreviewButton->setText(tr("Update %1 Previews").arg(outdated));
}

void PageOverview::createPreviews(bool all)
{
    if (PageCount::isDrawing()) {
        QTimer::singleShot(20, this, [this, all]() { createPreviews(all); });
        return;
    }
    if (mCreating || !isVisible() || !Gui::pagesReady || Gui::exporting() || Gui::ContinuousPage())
        return;

    QList<int> indexes, numbers;
    for (int i = 0; i < mStructure.pages().size(); i++) {
        if (all || !mPreviews.contains(previewKey(i, true))) {
            indexes << i;
            numbers << mStructure.pages()[i].number;
        }
    }
    if (indexes.isEmpty())
        return;

    mCreating = true;
    QProgressDialog progress(tr("Creating page previews..."), tr("Cancel"), 0, int(numbers.size()), this);
    progress.setWindowTitle(tr("Page Overview"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(1000);
    const bool complete = gui->renderPageImages(numbers, QSize(PreviewSize, PreviewSize) * devicePixelRatioF(),
                                                [&](int i, const QImage &image) {
        storePreview(indexes[i], image);
        progress.setValue(i + 1);
        return !progress.wasCanceled();
    });
    mCancelled = !complete;
    mCreating  = false;
    updatePreviews();
}

/****************************************************************************
 * Actions
 ***************************************************************************/

QList<QTreeWidgetItem *> PageOverview::selectedPages() const
{
    QList<QTreeWidgetItem *> result;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if (!(*it)->isSelected() || (*it)->type() != PageItem)
            continue;
        if (!result.isEmpty() && result.first()->parent() != (*it)->parent())
            return QList<QTreeWidgetItem *>();
        result << *it;
    }
    // no gaps
    for (int i = 1; i < result.size(); i++)
        if (page(result[i]).top != page(result[i - 1]).bottom + 1)
            return QList<QTreeWidgetItem *>();
    return result;
}

void PageOverview::updateActions()
{
    const QList<QTreeWidgetItem *> pages = selectedPages();
    QTreeWidgetItem *target = nullptr;
    QList<QPair<QString, bool>> joined;
    mMerge->setEnabled(pages.size() > 1 || joinSelection(target, joined));
    bool split = false;
    if (pages.size() == 1) {
        const PageStructure::Page &p = page(pages.first());
        split = SubmodelPages::pageContent(LDrawModelSource(&lpub->ldrawFile),
                                           mStructure.models()[p.model].modelName, p.top, p.bottom).steps > 1 ||
                !SubmodelPages::joinedSubmodels(lpub->ldrawFile.contents(mStructure.models()[p.model].modelName),
                                                p.top, p.bottom).isEmpty();
    }
    mSplit->setEnabled(split);
    const bool submodels = !selectedSubmodels().isEmpty();
    bool mainPages = false;
    for (const QTreeWidgetItem *item : mTree->selectedItems())
        mainPages |= item->type() == PageItem && mStructure.models()[page(item).model].parent < 0;
    mDelete->setText(submodels && !mainPages ? tr("Delete (Ignore This Submodel)") : tr("Delete"));
    mDelete->setEnabled(submodels || mainPages);
    const QList<PageStructure::Page> exported = pagesToHide();
    mHide->setEnabled(!exported.isEmpty());
    mHide->setChecked(!exported.isEmpty() && std::all_of(exported.begin(), exported.end(), [this](const PageStructure::Page &p) {
        return SubmodelPages::isPageHidden(lpub->ldrawFile.contents(mStructure.models()[p.model].modelName), p.top, p.bottom);
    }));
    mSubmodelsFirst->setEnabled(mStructure.models().size() > 1);
    mDefaultOrder->setEnabled(std::any_of(mStructure.models().begin(), mStructure.models().end(),
                                          [](const PageStructure::Model &m) { return m.placed; }));
    mInfo->setText(mStructure.pages().isEmpty() ? tr("Open a model file to see its pages.")
                                                : tr("Drag pages or submodels to move them. Drop a page or a submodel on "
                                                     "another page to merge them."));
}

bool PageOverview::applyEdits(const QList<LineEdit> &edits, const QString &name)
{
    return SubmodelUsages::applyEdits(edits, name);
}

void PageOverview::submodelsFirst()
{
    const LDrawModelSource source(&lpub->ldrawFile);
    const QString top = lpub->ldrawFile.topLevelFile();

    // after the cover pages
    int line = SubmodelPages::firstContentLine(source, top);
    for (const PageStructure::Page &page : mStructure.pages()) {
        if (page.model != 0)
            continue;
        const SubmodelPages::PageContent content = SubmodelPages::pageContent(source, top, page.top, page.bottom);
        if (!content.coverPage && !content.insertedPage) {
            line = qMax(line, page.top);
            break;
        }
    }
    applyEdits(SubmodelPages::placeSubmodels(source, SubmodelUsages::models(),
                                             SubmodelPages::submodelsForFront(source, top), top, line), "submodelsFirst");
}

void PageOverview::defaultOrder()
{
    applyEdits(SubmodelPages::unplaceSubmodel(SubmodelUsages::models(), LDrawModelSource(&lpub->ldrawFile), QString(), false),
               "defaultPageOrder");
}

void PageOverview::mergeRange(const QString &modelName, int top, int bottom)
{
    QString error;
    const LDrawModelSource source(&lpub->ldrawFile);
    top = qMax(top, SubmodelPages::firstContentLine(source, modelName));
    if (!applyEdits(SubmodelPages::mergePages(source, modelName, top, bottom, error), "mergePages") && !error.isEmpty())
        emit gui->messageSig(LOG_WARNING, error);
}

void PageOverview::mergePages()
{
    QTreeWidgetItem *target = nullptr;
    QList<QPair<QString, bool>> submodels;
    if (joinSelection(target, submodels)) {
        joinSubmodels(target, submodels);
        return;
    }
    const QList<QTreeWidgetItem *> pages = selectedPages();
    if (pages.size() > 1)
        mergeRange(model(pages.first()->parent()).modelName, page(pages.first()).top, page(pages.last()).bottom);
}

bool PageOverview::joinSelection(QTreeWidgetItem *&target, QList<QPair<QString, bool>> &submodels) const
{
    // the models of the selected items, and their last selected page
    QList<QTreeWidgetItem *> models, pages;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if (!(*it)->isSelected())
            continue;
        QTreeWidgetItem *item = (*it)->type() == PageItem ? (*it)->parent() : *it;
        if ((*it)->type() == ModelItem && !item->parent())
            return false;
        int index = models.indexOf(item);
        if (index < 0) {
            index = models.size();
            models << item;
            pages << nullptr;
        }
        if ((*it)->type() == PageItem) {
            if (pages[index] && !item->parent())
                return false;               // only one page of the main model
            pages[index] = *it;
        }
    }
    if (models.size() < 2)
        return false;

    // on a page of the model that is not in one of the others
    const LDrawModelSource source(&lpub->ldrawFile);
    int host = -1;
    for (int i = 0; i < models.size() && host < 0; i++) {
        bool inOther = false;
        for (QTreeWidgetItem *other : models)
            inOther |= other != models[i] && SubmodelPages::containsSubmodel(source, model(other).modelName, model(models[i]).modelName);
        if (!inOther)
            host = i;
    }
    if (host < 0)
        return false;
    target = pages[host];
    for (int i = models[host]->childCount() - 1; i >= 0 && !target; i--)
        if (models[host]->child(i)->type() == PageItem)
            target = models[host]->child(i);
    for (int i = 0; i < models.size(); i++)
        if (i != host)
            submodels << qMakePair(model(models[i]).modelName, model(models[i]).mirrored);
    return target;
}

void PageOverview::joinSubmodels(const QTreeWidgetItem *target, const QList<QPair<QString, bool>> &submodels)
{
    const PageStructure::Page p = page(target);
    const QString modelName = mStructure.models()[p.model].modelName;
    const LDrawModelSource source(&lpub->ldrawFile);
    QString error;
    for (const auto &submodel : submodels)
        if (submodel.first.compare(modelName, Qt::CaseInsensitive) == 0 ||
            SubmodelPages::containsSubmodel(source, submodel.first, modelName))
            error = tr("%1 cannot be shown on a page of its own parts.").arg(SubmodelUsages::title(submodel.first));
    if (error.isEmpty())
        JoinedPages::join(modelName, p.top, p.bottom, submodels, error);
    if (!error.isEmpty())
        QMessageBox::information(this, tr("Page Overview"), error);
}

void PageOverview::splitPage()
{
    const QList<QTreeWidgetItem *> pages = selectedPages();
    if (pages.size() != 1)
        return;
    QString error;
    const PageStructure::Page p = page(pages.first());
    if (JoinedPages::separate(mStructure.models()[p.model].modelName, p.top, p.bottom))
        return;
    if (!applyEdits(SubmodelPages::splitPage(LDrawModelSource(&lpub->ldrawFile), mStructure.models()[p.model].modelName,
                                             p.top, p.bottom, error), "splitPage") && !error.isEmpty())
        emit gui->messageSig(LOG_WARNING, error);
}

QList<QTreeWidgetItem *> PageOverview::selectedSubmodels() const
{
    QList<QTreeWidgetItem *> result;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if (!(*it)->isSelected())
            continue;
        QTreeWidgetItem *item = (*it)->type() == PageItem ? (*it)->parent() : *it;
        if (item && model(item).parent >= 0 && !result.contains(item))
            result << item;
    }
    return result;
}

void PageOverview::deleteSelection()
{
    QList<PageStructure::Page> pages;
    int mainPages = 0;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if ((*it)->type() != PageItem || mStructure.models()[page(*it).model].parent >= 0)
            continue;
        mainPages++;
        if ((*it)->isSelected())
            pages << page(*it);
    }
    if (!pages.isEmpty() && pages.size() == mainPages) {
        QMessageBox::information(this, tr("Page Overview"), tr("Not all pages of the main model can be deleted."));
        return;
    }

    const LDrawModelSource source(&lpub->ldrawFile);
    const QString mainModel = mStructure.models().isEmpty() ? QString() : mStructure.models().first().modelName;
    std::sort(pages.begin(), pages.end(), [](const PageStructure::Page &a, const PageStructure::Page &b) { return a.top > b.top; });

    // the parts would be missing in the model
    const QStringList lines = source.lines(mainModel);
    int parts = 0;
    for (const PageStructure::Page &p : pages)
        for (int i = p.top; i <= p.bottom && i < lines.size(); i++)
            parts += lines[i].trimmed().startsWith(QLatin1String("1 "));
    if (parts && QMessageBox::question(this, tr("Delete Pages"),
                                       tr("This also removes everything that is added on the selected pages from the model "
                                          "(parts and submodels: %1).\n\nDelete the pages?").arg(parts),
                                       QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
        return;

    QList<LineEdit> edits;
    for (const PageStructure::Page &p : pages) {        // from the last to the first
        QString error;
        edits << SubmodelPages::deletePages(EditedModels(source, edits), mainModel, p.top, p.bottom, error);
        if (!error.isEmpty()) {
            QMessageBox::information(this, tr("Page Overview"), error);
            return;
        }
    }
    for (QTreeWidgetItem *item : selectedSubmodels())
        edits << SubmodelPages::ignoreSubmodel(EditedModels(source, edits), SubmodelUsages::models(),
                                               model(item).modelName, model(item).mirrored);
    applyEdits(edits, "deletePages");
}

/* the selected pages and those of the selected submodels, from the last to the first */
QList<PageStructure::Page> PageOverview::pagesToHide() const
{
    QList<PageStructure::Page> pages;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if ((*it)->type() != PageItem)
            continue;
        bool selected = false;
        for (const QTreeWidgetItem *item = *it; item && !selected; item = item->parent())
            selected = item->isSelected();
        if (selected)
            pages << page(*it);
    }
    std::sort(pages.begin(), pages.end(), [](const PageStructure::Page &a, const PageStructure::Page &b) { return a.top > b.top; });
    return pages;
}

void PageOverview::hideSelection(bool hide)
{
    const LDrawModelSource source(&lpub->ldrawFile);
    QList<LineEdit> edits;
    for (const PageStructure::Page &p : pagesToHide())
        edits << SubmodelPages::hidePage(EditedModels(source, edits), mStructure.models()[p.model].modelName,
                                         p.top, p.bottom, hide);
    applyEdits(edits, "hidePages");
}

/* line for content before the item with the given index */
int PageOverview::targetLine(QTreeWidgetItem *item, int index) const
{
    const LDrawModelSource source(&lpub->ldrawFile);
    const QString modelName = model(item).modelName;
    for (int i = index; i < item->childCount(); i++)
        if (item->child(i)->type() == PageItem)
            return qMax(page(item->child(i)).top, SubmodelPages::firstContentLine(source, modelName));
    return SubmodelPages::endOfContent(source.lines(modelName));
}

/* Place the pages of submodels before the item with the given index */
void PageOverview::placeAt(QTreeWidgetItem *item, int index, const QList<QTreeWidgetItem *> &submodels)
{
    // a submodel cannot be assembled within itself
    for (QTreeWidgetItem *parent = item; parent; parent = parent->parent()) {
        for (QTreeWidgetItem *submodel : submodels) {
            if (model(parent).modelName.compare(model(submodel).modelName, Qt::CaseInsensitive) == 0) {
                emit gui->messageSig(LOG_WARNING, tr("%1 cannot be moved into itself.")
                                     .arg(SubmodelUsages::title(model(submodel).modelName)));
                return;
            }
        }
    }

    // All submodels between two pages are at the same line, so their order is given by the commands
    int first = index, last = index;
    while (first > 0 && item->child(first - 1)->type() == ModelItem)
        first--;
    while (last < item->childCount() && item->child(last)->type() == ModelItem)
        last++;
    QList<QPair<QString, bool>> order;
    const auto append = [&](QTreeWidgetItem *submodel) {
        order << qMakePair(model(submodel).modelName, model(submodel).mirrored);
    };
    for (int i = first; i < index; i++)
        if (!submodels.contains(item->child(i)))
            append(item->child(i));
    for (QTreeWidgetItem *submodel : submodels)
        append(submodel);
    for (int i = index; i < last; i++)
        if (!submodels.contains(item->child(i)) && model(item->child(i)).placed)
            append(item->child(i));

    applyEdits(SubmodelPages::placeSubmodels(LDrawModelSource(&lpub->ldrawFile), SubmodelUsages::models(), order,
                                             model(item).modelName, targetLine(item, index)), "moveSubmodel");
}

void PageOverview::dropItems(QTreeWidgetItem *target, int index, QTreeWidgetItem *onto)
{
    // items may have been replaced since the drop
    bool valid = false;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it)
        valid |= *it == target;
    if (!valid || index < 0 || index > target->childCount())
        return;

    QList<QTreeWidgetItem *> submodels;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it)
        if ((*it)->isSelected() && (*it)->type() == ModelItem && (*it)->parent())
            submodels << *it;
    if (!submodels.isEmpty() && onto) {
        QList<QPair<QString, bool>> names;
        for (QTreeWidgetItem *item : submodels)
            names << qMakePair(model(item).modelName, model(item).mirrored);
        joinSubmodels(onto, names);
        return;
    }
    if (!submodels.isEmpty()) {
        placeAt(target, index, submodels);
        return;
    }

    const QList<QTreeWidgetItem *> pages = selectedPages();
    if (pages.isEmpty()) {
        emit gui->messageSig(LOG_WARNING, tr("Only consecutive pages of one model can be moved together."));
        return;
    }
    const QString modelName = model(pages.first()->parent()).modelName;
    if (onto && model(target).modelName != modelName && model(pages.first()->parent()).parent >= 0) {
        joinSubmodels(onto, { qMakePair(modelName, model(pages.first()->parent()).mirrored) });
        return;
    }
    if (model(target).modelName != modelName) {
        emit gui->messageSig(LOG_WARNING, tr("A page can only be moved within its model. "
                                             "Move the submodel to change where its pages are."));
        return;
    }

    const LDrawModelSource source(&lpub->ldrawFile);
    const int top = qMax(page(pages.first()).top, SubmodelPages::firstContentLine(source, modelName));
    const int bottom = page(pages.last()).bottom;
    QString error;

    if (!onto) {
        // a submodel with a command right before the target keeps its position before the pages
        const QTreeWidgetItem *previous = index > 0 ? target->child(index - 1) : nullptr;
        const int line = previous && previous->type() == ModelItem && model(previous).placed ? model(previous).commandLine + 1
                                                                                             : targetLine(target, index);
        applyEdits(SubmodelPages::movePages(source, modelName, top, bottom, line, error), "movePages");
    } else if (!pages.contains(onto)) {
        // move the pages next to the other page if necessary, and merge them
        const int ontoTop = qMax(page(onto).top, SubmodelPages::firstContentLine(source, modelName));
        const int ontoBottom = page(onto).bottom;
        const int size = bottom - top + 1;
        const bool before = bottom < ontoTop;
        QList<LineEdit> edits;
        int mergeTop = qMin(top, ontoTop), mergeBottom = qMax(bottom, ontoBottom);
        if (before ? bottom + 1 != ontoTop : ontoBottom + 1 != top) {
            edits = SubmodelPages::movePages(source, modelName, top, bottom, before ? ontoTop : ontoBottom + 1, error);
            mergeTop    = before ? ontoTop - size : ontoTop;
            // a STEP line is added if the last step has none
            const int added = edits.isEmpty() ? 0 : EditedModels(source, edits).lines(modelName).size() - source.lines(modelName).size();
            mergeBottom = before ? ontoBottom : ontoBottom + size + added;
        }
        if (error.isEmpty()) {
            const EditedModels edited(source, edits);
            const QList<LineEdit> merge = SubmodelPages::mergePages(edited, modelName, mergeTop, mergeBottom, error);
            if (error.isEmpty())
                applyEdits(edits + merge, "mergePages");
        }
    }
    if (!error.isEmpty())
        QMessageBox::information(this, tr("Page Overview"), error);
}

void PageOverview::showContextMenu(const QPoint &position)
{
    QTreeWidgetItem *item = mTree->itemAt(position);
    if (!item)
        return;

    const LDrawModelSource source(&lpub->ldrawFile);
    QMenu menu;
    QAction *gotoAction = menu.addAction(tr("Go To Page"));
    QAction *firstAction = nullptr, *defaultAction = nullptr;
    if (item->type() == PageItem) {
        menu.addSeparator();
        menu.addAction(mMerge);
        menu.addAction(mSplit);
        menu.addAction(mHide);
        menu.addAction(mDelete);
        menu.addSeparator();
        const PageStructure::Page &p = page(item);
        SubmodelUsages::addToMenu(menu, mStructure.models()[p.model].modelName, p.top, p.bottom);
    } else {
        const PageStructure::Model &m = model(item);
        if (m.parent >= 0) {
            menu.addSeparator();
            firstAction = menu.addAction(tr("Assemble at the Beginning"));
            defaultAction = menu.addAction(tr("Assemble Before First Use"));
            defaultAction->setEnabled(m.placed);
            menu.addAction(mHide);
            menu.addAction(mDelete);
            menu.addSeparator();
            QMenu *uses = menu.addMenu(tr("Show in All Steps That Use It As"));
            SubmodelUsages::addActions(*uses, SubmodelPages::allUsages(source, SubmodelUsages::models(), m.modelName));
        }
    }
    menu.addSeparator();
    QAction *allAction = menu.addAction(tr("Create All Previews Again"));
    menu.addAction(mAutoPreviews);

    QAction *action = menu.exec(mTree->viewport()->mapToGlobal(position));
    if (!action || SubmodelUsages::trigger(action))
        return;
    if (action == gotoAction) {
        while (item->type() == ModelItem && item->childCount())
            item = item->child(0);
        gui->cyclePageDisplay(page(item).number);
    } else if (action == firstAction) {
        QTreeWidgetItem *top = mTree->topLevelItem(0);
        int index = 0;
        while (index < top->childCount() && top->child(index)->type() == PageItem) {
            const PageStructure::Page &p = page(top->child(index));
            const SubmodelPages::PageContent content = SubmodelPages::pageContent(source, model(top).modelName, p.top, p.bottom);
            if (!content.coverPage && !content.insertedPage)
                break;
            index++;
        }
        placeAt(top, index, { item });
    } else if (action == defaultAction) {
        const PageStructure::Model &m = model(item);
        applyEdits(SubmodelPages::unplaceSubmodel(SubmodelUsages::models(), source, m.modelName, m.mirrored), "moveSubmodel");
    } else if (action == allAction) {
        createPreviews(true);
    }
}

/****************************************************************************
 * Tests
 ***************************************************************************/

#ifdef GUITEST

QString PageOverview::modelLines(const QString &modelName) const
{
    return lpub->ldrawFile.contents(modelName).join('\n');
}

void PageOverview::selectPages(const QString &numbers)
{
    const QStringList list = numbers.split(' ');
    for (QTreeWidgetItemIterator it(mTree); *it; ++it)
        (*it)->setSelected((*it)->type() == PageItem ? list.contains(QString::number(page(*it).number))
                                                     : list.contains(SubmodelUsages::title(model(*it).modelName)));
}

void PageOverview::moveSelectionTo(int pageNumber)
{
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        if ((*it)->type() == PageItem && page(*it).number == qAbs(pageNumber)) {
            QTreeWidgetItem *item = *it;
            // negative: merge with this page
            dropItems(item->parent(), item->parent()->indexOfChild(item), pageNumber < 0 ? item : nullptr);
            return;
        }
    }
}

QString PageOverview::treeText() const
{
    QString result;
    for (QTreeWidgetItemIterator it(mTree); *it; ++it) {
        int depth = 0;
        for (QTreeWidgetItem *parent = (*it)->parent(); parent; parent = parent->parent())
            depth++;
        result += QString(depth * 2, ' ') + (*it)->text(0).replace('\n', " | ") + "\n";
    }
    return result;
}

#endif // GUITEST
