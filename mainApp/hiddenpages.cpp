/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "hiddenpages.h"

#include <QAction>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>

#include <algorithm>

#include "lpub.h"
#include "lpub_object.h"
#include "stepnumbering.h"
#include "submodelpages.h"
#include "submodelusage.h"

namespace {

const char HideAction[] = "hidePageAct";

const int MarkKey = 0x4850;     // key of QGraphicsItem::data

/* A label in the corner of the page, it does not take mouse events */
class HiddenMark : public QGraphicsItem
{
public:
    explicit HiddenMark(int pageHeight)
        : mText(QObject::tr("Not exported"))
    {
        mFont.setPixelSize(qMax(10, pageHeight / 45));
        const QFontMetricsF metrics(mFont);
        mRect = QRectF(0, 0, metrics.horizontalAdvance(mText) + metrics.height(), metrics.height() * 1.4);
        setAcceptedMouseButtons(Qt::NoButton);
        setZValue(900);
        setData(MarkKey, true);
    }

    QRectF boundingRect() const override { return mRect; }
    QPainterPath shape() const override  { return QPainterPath(); }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(90, 90, 90, 220));
        painter->drawRect(mRect);
        painter->setPen(Qt::white);
        painter->setFont(mFont);
        painter->drawText(mRect, Qt::AlignCenter, mText);
    }

private:
    const QString mText;
    QFont  mFont;
    QRectF mRect;
};

/* the record of a page, false if it is not counted yet */
bool findPage(int number, PageStructure::Page &result, QString &modelName)
{
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages()) {
        if (page.number == number) {
            result = page;
            modelName = structure.models()[page.model].modelName;
            return true;
        }
    }
    return false;
}

bool pageIsHidden(const ModelSource &source, const PageStructure &structure, const PageStructure::Page &page)
{
    return SubmodelPages::isPageHidden(source.lines(structure.models()[page.model].modelName), page.top, page.bottom);
}

SubmodelPages::PageContent content(const ModelSource &source, const PageStructure &structure, const PageStructure::Page &page)
{
    return SubmodelPages::pageContent(source, structure.models()[page.model].modelName, page.top, page.bottom);
}

} // namespace

bool HiddenPages::isHidden(int number)
{
    PageStructure::Page page;
    QString modelName;
    return findPage(number, page, modelName) &&
           SubmodelPages::isPageHidden(lpub->ldrawFile.contents(modelName), page.top, page.bottom);
}

void HiddenPages::addToMenu(QMenu &menu)
{
    PageStructure::Page page;
    QString modelName;
    if (!Gui::pagesReady || !findPage(Gui::displayPageNum, page, modelName))
        return;
    QAction *action = menu.addAction(QObject::tr("Do Not Export This Page"));
    action->setObjectName(HideAction);
    action->setCheckable(true);
    action->setChecked(HiddenPages::isHidden(page.number));
    action->setStatusTip(QObject::tr("Leave this page out when the instructions are exported or printed, the model does not change"));
}

bool HiddenPages::trigger(QAction *action)
{
    if (!action || action->objectName() != QLatin1String(HideAction))
        return false;
    PageStructure::Page page;
    QString modelName;
    if (!Gui::pagesReady || !findPage(Gui::displayPageNum, page, modelName))
        return true;
    const LDrawModelSource source(&lpub->ldrawFile);
    SubmodelUsages::applyEdits(SubmodelPages::hidePage(source, modelName, page.top, page.bottom, action->isChecked()),
                               "hidePage");
    return true;
}

void HiddenPages::updateMark()
{
    QGraphicsScene *scene = gui->pagescene();
    if (!scene || Gui::exporting())
        return;
    const QList<QGraphicsItem *> items = scene->items();
    for (QGraphicsItem *item : items) {
        if (item->data(MarkKey).toBool()) {
            scene->removeItem(item);
            delete item;
        }
    }
    if (!items.isEmpty() && HiddenPages::isHidden(Gui::displayPageNum))
        scene->addItem(new HiddenMark(lpub->pageSize(lpub->page.meta.LPub.page, YY)));
}

int HiddenPages::shownNumber(int pageNumber)
{
    // the structure contains at least the pages before the displayed one
    const LDrawModelSource source(&lpub->ldrawFile);
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages())
        if (page.number < Gui::displayPageNum && pageIsHidden(source, structure, page) &&
            !content(source, structure, page).coverPage)            // cover pages have no number
            pageNumber--;
    return pageNumber;
}

void HiddenPages::pageCounted(int &stepNumberOffset)
{
    const LDrawModelSource source(&lpub->ldrawFile);
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    if (!structure.pages().isEmpty() && pageIsHidden(source, structure, structure.pages().last()))
        stepNumberOffset -= content(source, structure, structure.pages().last()).steps;
}

int HiddenPages::uncountedSteps(const PageStructure &structure, int index)
{
    const LDrawModelSource source(&lpub->ldrawFile);
    const int model = structure.pages()[index].model;
    int steps = 0;
    for (int i = 0; i <= index; i++) {
        const PageStructure::Page &page = structure.pages()[i];
        if (page.model != model)
            continue;
        // a number that is set starts a new count
        const QStringList lines = source.lines(structure.models()[model].modelName);
        for (int line = page.top; line <= page.bottom && line < lines.size(); line++)
            if (StepNumbering::numberInLine(lines[line]) >= 0)
                steps = 0;
        if (i < index && pageIsHidden(source, structure, page))
            steps += content(source, structure, page).steps;
    }
    return steps;
}

HiddenPages::Export::Export()
{
    if (Gui::processOption == EXPORT_CURRENT_PAGE)
        return;
    const LDrawModelSource source(&lpub->ldrawFile);
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages())
        if (pageIsHidden(source, structure, page))
            mSkipped << page.number;
}

void HiddenPages::Export::removeFrom(QList<int> &pages) const
{
    pages.erase(std::remove_if(pages.begin(), pages.end(), [this](int page) { return skips(page); }), pages.end());
}

bool HiddenPages::Export::limit(int &first, int &last) const
{
    while (first <= last && skips(first))
        first++;
    while (first <= last && skips(last))
        last--;
    return first <= last;
}

void HiddenPages::Export::showNothingLeft()
{
    const QString text = QObject::tr("All selected pages are marked with \"Do Not Export This Page\".");
    if (Preferences::modeGUI)
        QMessageBox::information(gui, QObject::tr("Export"), text);
    else
        emit gui->messageSig(LOG_ERROR, text);
}
