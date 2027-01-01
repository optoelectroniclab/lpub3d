/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "pagecheck.h"

#include "csiitem.h"
#include "declarations.h"
#include "lgraphicsview.h"
#include "lpub.h"
#include "step.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QGraphicsObject>
#include <QGraphicsTextItem>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QTextDocument>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr qreal Tolerance   = 3.0;      // pixels
constexpr qreal CoveredPart = 0.02;     // smaller overlaps are not reported

struct Content
{
    QGraphicsItem *item;
    QGraphicsItem *container;           // the box (callout, parts list) around it, if any
    int            object;
    QString        name;
    QRectF         rect;                // on the page
    QImage         image;               // only its opaque pixels cover something
};

bool isBox(int object)
{
    return object == CalloutBackgroundObj || object == PartsListBackgroundObj || object == SubModelBackgroundObj;
}

int objectOf(const QGraphicsItem *item)
{
    const QVariant id = item->data(ObjectId);
    return id.isValid() ? id.toInt() : int(UndefinedObj);
}

QString nameOf(const QGraphicsItem *item, int object)
{
    switch (object) {
    case AssemObj: {
        const CsiItem *csi = dynamic_cast<const CsiItem *>(item);
        return csi && csi->step ? QObject::tr("assembly of step %1").arg(csi->step->stepNumber.shown()) : QObject::tr("assembly");
    }
    case StepNumberObj: {
        const QGraphicsTextItem *text = dynamic_cast<const QGraphicsTextItem *>(item);
        return text ? QObject::tr("step number %1").arg(text->toPlainText()) : QObject::tr("step number");
    }
    case CalloutBackgroundObj:     return QObject::tr("callout");
    case PartsListBackgroundObj:   return QObject::tr("parts list");
    case SubModelBackgroundObj:    return QObject::tr("submodel preview");
    case PageNumberObj:            return QObject::tr("page number");
    case SubmodelInstanceCountObj: return QObject::tr("submodel count");
    case RotateIconBackgroundObj:  return QObject::tr("rotate icon");
    case InsertPixmapObj:          return QObject::tr("picture");
    case InsertTextObj:
    case PageAttributeTextObj: {
        const QGraphicsTextItem *text = dynamic_cast<const QGraphicsTextItem *>(item);
        const QString words = text ? text->toPlainText().simplified() : QString();
        return words.isEmpty() ? QString() : QObject::tr("text \"%1\"").arg(words.size() > 30 ? words.left(29) + QChar(0x2026) : words);
    }
    default:                       return QString();
    }
}

QList<Content> contents(QGraphicsScene *scene)
{
    QList<Content> result;
    const QList<QGraphicsItem *> items = scene->items();
    for (QGraphicsItem *item : items) {
        if (!item->isVisible())
            continue;
        Content content { item, nullptr, objectOf(item), QString(), QRectF(), QImage() };
        content.name = nameOf(item, content.object);
        if (content.name.isEmpty())
            continue;
        QRectF rect = item->boundingRect();
        if (const QGraphicsTextItem *text = dynamic_cast<const QGraphicsTextItem *>(item)) {
            const qreal margin = text->document()->documentMargin();
            rect.adjust(margin, margin, -margin, -margin);
        }
        content.rect = item->mapRectToScene(rect);
        if (rect.isEmpty())
            continue;
        if (content.object == AssemObj || content.object == InsertPixmapObj)
            if (const QGraphicsPixmapItem *pixmap = dynamic_cast<const QGraphicsPixmapItem *>(item))
                content.image = pixmap->pixmap().toImage();
        for (QGraphicsItem *parent = item->parentItem(); parent && !content.container; parent = parent->parentItem())
            if (isBox(objectOf(parent)))
                content.container = parent;
        result << content;
    }
    return result;
}

bool isOpaque(const Content &content, const QPointF &point)
{
    if (content.image.isNull())
        return true;
    const QPointF local = content.item->mapFromScene(point) - content.item->boundingRect().topLeft();
    const QPoint pixel(int(local.x()), int(local.y()));
    return content.image.rect().contains(pixel) && qAlpha(content.image.pixel(pixel)) > 40;
}

/* number of sample points in the area that all of the contents cover */
int coveredPoints(const QRectF &area, const QList<const Content *> &all, QRectF *covered = nullptr)
{
    constexpr qreal Step = 3.0;
    int count = 0;
    for (qreal y = area.top() + Step / 2; y < area.bottom(); y += Step)
        for (qreal x = area.left() + Step / 2; x < area.right(); x += Step) {
            const QPointF point(x, y);
            if (!std::all_of(all.begin(), all.end(), [&point](const Content *content) { return isOpaque(*content, point); }))
                continue;
            count++;
            if (covered)
                *covered |= QRectF(x - Step / 2, y - Step / 2, Step, Step);
        }
    return count;
}

/* Marks a problem on the displayed page for some seconds */

class ProblemMark : public QGraphicsObject
{
public:
    explicit ProblemMark(const QRectF &rect) : mRect(rect)
    {
        setZValue(100000);
        setAcceptedMouseButtons(Qt::NoButton);
        QTimer::singleShot(4000, this, [this]() { delete this; });
    }
    QRectF boundingRect() const override { return mRect.adjusted(-4, -4, 4, 4); }
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        QPen pen(QColor(230, 0, 0), 3, Qt::DashLine);
        pen.setCosmetic(true);
        painter->setPen(pen);
        painter->setBrush(QColor(230, 0, 0, 30));
        painter->drawRect(mRect);
    }

private:
    QRectF mRect;
};

PageCheckWindow *checkWindow = nullptr;

} // namespace

/****************************************************************************
 * Check
 ***************************************************************************/

QList<PageProblem> PageCheck::check(QGraphicsScene *scene, const QRectF &pageRect, int page)
{
    QList<PageProblem> result;
    const QList<Content> all = contents(scene);

    const auto capital = [](QString text) { return text.isEmpty() ? text : text.replace(0, 1, text[0].toUpper()); };

    // cut off at the edge of the page, not again for the content of a box
    const auto isOutside = [&pageRect](const QRectF &rect) {
        return !pageRect.adjusted(-Tolerance, -Tolerance, Tolerance, Tolerance).contains(rect);
    };
    // one problem is enough for something that does not fit on the page
    const auto isTooLarge = [&pageRect](const QRectF &rect) {
        return rect.width() > pageRect.width() + 2 * Tolerance || rect.height() > pageRect.height() + 2 * Tolerance;
    };
    for (const Content &content : all) {
        if (!isOutside(content.rect) ||
            (content.container && isOutside(content.container->sceneBoundingRect())))
            continue;
        const QRectF visible = content.rect & pageRect;
        QStringList edges;
        if (content.rect.top()    < pageRect.top()    - Tolerance) edges << QObject::tr("top");
        if (content.rect.bottom() > pageRect.bottom() + Tolerance) edges << QObject::tr("bottom");
        if (content.rect.left()   < pageRect.left()   - Tolerance) edges << QObject::tr("left");
        if (content.rect.right()  > pageRect.right()  + Tolerance) edges << QObject::tr("right");
        result << PageProblem { page,
                                isTooLarge(content.rect) ? QObject::tr("%1 is larger than the page").arg(capital(content.name)) :
                                visible.isEmpty() ? QObject::tr("%1 is outside of the page (%2)").arg(capital(content.name), edges.join(", "))
                                                  : QObject::tr("%1 is cut off (%2)").arg(capital(content.name), edges.join(", ")),
                                visible.isEmpty() ? pageRect : visible };
    }

    // content that covers other content of the page or of the same box
    for (int i = 0; i < all.size(); i++) {
        for (int j = i + 1; j < all.size(); j++) {
            const Content &a = all[i], &b = all[j];
            if (a.container != b.container || isTooLarge(a.rect) || isTooLarge(b.rect))
                continue;
            const QRectF common = a.rect & b.rect;
            if (common.width() <= Tolerance || common.height() <= Tolerance)
                continue;
            QRectF covered;
            const int count = coveredPoints(common, { &a, &b }, &covered);
            if (!count)
                continue;
            const int smaller = qMin(coveredPoints(a.rect, { &a }), coveredPoints(b.rect, { &b }));
            if (count < smaller * CoveredPart)
                continue;
            // the items are sorted from top to bottom
            result << PageProblem { page, QObject::tr("%1 covers %2").arg(capital(a.name), b.name), covered };
        }
    }
    // in reading order
    const auto position = [](const PageProblem &problem) { return QPair<int, qreal>(int(problem.area.top() / 100), problem.area.left()); };
    std::sort(result.begin(), result.end(), [&](const PageProblem &a, const PageProblem &b) { return position(a) < position(b); });
    return result;
}

/****************************************************************************
 * Window
 ***************************************************************************/

PageCheckWindow::PageCheckWindow(QWidget *parent) :
    QDialog(parent),
    mInfo(new QLabel(this)),
    mList(new QTreeWidget(this))
{
    setObjectName("PageCheckWindow");
    setWindowTitle(tr("Check Pages"));
    mInfo->setWordWrap(true);
    mList->setHeaderLabels({ tr("Page"), tr("Problem") });
    mList->setRootIsDecorated(false);
    mList->setUniformRowHeights(true);

    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *again = buttons->addButton(tr("Check Again"), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    connect(again, &QPushButton::clicked, this, []() { checkAll(); });
    connect(mList, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) { open(item); });
    connect(mList, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) { open(item); });

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(mInfo);
    layout->addWidget(mList);
    layout->addWidget(buttons);
    resize(520, 360);
}

void PageCheckWindow::setProblems(const QList<PageProblem> &problems, int pages)
{
    mProblems = problems;
    mList->clear();
    for (const PageProblem &problem : problems)
        new QTreeWidgetItem(mList, { QString::number(problem.page), problem.text });
    mList->resizeColumnToContents(0);
    mInfo->setText(problems.isEmpty() ? tr("No problems found. Pages checked: %1.").arg(pages)
                                      : tr("Pages checked: %1. Click a problem to see it on the page. "
                                           "Some overlaps can be intended, nothing is changed.").arg(pages));
}

void PageCheckWindow::open(const QTreeWidgetItem *item)
{
    const PageProblem problem = mProblems.value(mList->indexOfTopLevelItem(const_cast<QTreeWidgetItem *>(item)));
    if (problem.page < 1 || problem.page > Gui::maxPages || Gui::exporting())
        return;
    if (Gui::displayPageNum != problem.page)
        gui->cyclePageDisplay(problem.page);
    if (Gui::displayPageNum == problem.page && gui->pagescene())
        gui->pagescene()->addItem(new ProblemMark(problem.area));
}

void PageCheckWindow::showProblems(const QList<PageProblem> &problems, int pages)
{
    if (!checkWindow) {
        checkWindow = new PageCheckWindow(gui);
        // the problems belong to the open file
        const QAction *action = gui->getAct("checkPagesAct.1");
        connect(action, &QAction::changed, checkWindow, [action]() {
            if (!action->isEnabled())
                checkWindow->close();
        });
    }
    checkWindow->setProblems(problems, pages);
    checkWindow->show();
    checkWindow->raise();
}

void PageCheckWindow::checkAll()
{
    if (Gui::exporting() || Gui::ContinuousPage() || Gui::getCurFile().isEmpty())
        return;

    QList<int> pages;
    for (int page = 1 + Gui::pa; page <= Gui::maxPages; page++)
        pages << page;

    QList<PageProblem> problems;
    QProgressDialog progress(tr("Checking the pages..."), tr("Cancel"), 0, int(pages.size()), gui);
    progress.setWindowTitle(tr("Check Pages"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(500);
    int checked = 0;
    gui->renderPageImages(pages, QSize(), [&](int i, const QImage &) {
        checked = i + 1;
        progress.setValue(checked);
        return !progress.wasCanceled();
    }, [&](QGraphicsScene *scene, const QRectF &pageRect, int page) {
        problems << PageCheck::check(scene, pageRect, page);
    });
    showProblems(problems, checked);
}

#ifdef GUITEST
QString PageCheckWindow::text() const
{
    QString result = mInfo->text() + "\n";
    for (const PageProblem &problem : mProblems)
        result += QString("%1\t%2\t%3,%4 %5x%6\n").arg(problem.page).arg(problem.text).arg(qRound(problem.area.x()))
                      .arg(qRound(problem.area.y())).arg(qRound(problem.area.width())).arg(qRound(problem.area.height()));
    return result;
}

void PageCheckWindow::showProblem(int index)
{
    open(mList->topLevelItem(index));
}
#endif
