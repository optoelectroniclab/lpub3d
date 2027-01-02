/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "pageinserts.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QRegularExpression>

#include "lpub.h"
#include "lpub_object.h"
#include "metaitem.h"
#include "pageshapeitem.h"
#include "ranges.h"

namespace {

const char PictureAction[] = "pageAddPictureAct";
const char TextAction[]    = "pageAddTextAct";
const char ArrowAction[]   = "pageAddArrowAct";
const char RectAction[]    = "pageAddRectangleAct";

/* the part of the page that a new picture fills */
const double PictureSize = 0.3;

/* the last line of the cover page before its STEP, false if there is none */
bool lastCoverLine(const Page *page, Where &last)
{
    static const QRegularExpression frontRx("^\\s*0\\s+!?LPUB\\s+INSERT\\s+COVER_PAGE(?:\\s+FRONT)?\\s*$");
    static const QRegularExpression backRx("^\\s*0\\s+!?LPUB\\s+INSERT\\s+COVER_PAGE\\s+BACK\\b");
    static const QRegularExpression stepRx("^\\s*0\\s+(?:(?:ROT)?STEP|NOFILE)\\b");
    const QString modelName = lpub->ldrawFile.topLevelFile();
    const QStringList lines = lpub->ldrawFile.contents(modelName);
    int line = int(page->backCover ? lines.lastIndexOf(backRx) : lines.indexOf(frontRx));
    if (line < 0)
        return false;
    while (line + 1 < lines.size() && !lines[line + 1].contains(stepRx))
        line++;
    last = Where(modelName, line);
    return true;
}

/* the last line of the first step of the page, before its STEP */
bool lastLine(Page *page, Where &last)
{
    if (page->coverPage)
        return lastCoverLine(page, last);
    // steps without content are not on the page
    static const QRegularExpression contentRx("^\\s*(?:[1-5]\\s|0\\s+!?LPUB\\s+INSERT\\s+(?:PAGE|MODEL|DISPLAY_MODEL|BOM)\\b)");
    static const QRegularExpression stepRx("^\\s*0\\s+(?:(?:ROT)?STEP|NOFILE)\\b");
    const Where top = page->topOfSteps();
    const QStringList lines = lpub->ldrawFile.contents(top.modelName);
    int line = top.lineNumber;
    while (line < lines.size() && !lines[line].contains(contentRx))
        line++;
    if (line >= lines.size())
        return false;
    while (line + 1 < lines.size() && !lines[line + 1].contains(stepRx))
        line++;
    last = Where(top.modelName, top.modelIndex, line);
    return true;
}

void addShape(const Where &last, PageShape::Kind kind, const QPointF &position)
{
    const PageShape shape = PageShapeItem::newShape(kind, position);
    PageShapeItem::selectNext(last + 1);
    MetaItem mi;
    mi.beginMacro("AddShape");
    mi.appendMeta(last, "0 !LPUB INSERT SHAPE " + shape.text());
    mi.endMacro();
}

QIcon shapeIcon(PageShape::Kind kind)
{
    PageShape shape;
    shape.kind = kind;
    shape.from = kind == PageShape::Arrow ? QPointF(0.05, 0.5) : QPointF(0.1, 0.2);
    shape.to   = kind == PageShape::Arrow ? QPointF(0.95, 0.5) : QPointF(0.9, 0.8);
    shape.size = 0.55;
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::black, 2));
    painter.setBrush(Qt::white);
    painter.drawPath(shape.path(pixmap.size(), pixmap.width()));
    return pixmap;
}

void addPicture(const Where &last, const QSizeF &pageSize, QPointF position)
{
    const QString picture = PageInserts::selectPicture();
    if (picture.isEmpty())
        return;
    const double scale = PageInserts::scaleToFit(picture, pageSize * PictureSize);
    if (scale <= 0.0) {
        QMessageBox::warning(gui, QObject::tr("Add Picture"), QObject::tr("The image %1 could not be loaded.").arg(picture));
        return;
    }
    // completely on the page
    const QSizeF size = QSizeF(QPixmap(picture).size()) * scale;
    const double margin = 0.02;
    position.setX(qBound(margin, position.x(), 1.0 - margin - size.width()  / pageSize.width()));
    position.setY(qBound(margin, position.y(), 1.0 - margin - size.height() / pageSize.height()));

    MetaItem mi;
    mi.beginMacro("AddPicture");
    mi.appendMeta(last, QString("0 !LPUB INSERT PICTURE \"%1\" SCALE %2 OFFSET %3 %4")
                            .arg(picture).arg(scale, 0, 'f', 4)
                            .arg(position.x(), 0, 'f', 4).arg(position.y(), 0, 'f', 4));
    mi.endMacro();
}

void addText(const Where &last, QPointF position)
{
    position.setX(qBound(0.0001, position.x(), 0.8));
    position.setY(qBound(0.0001, position.y(), 0.9));
    QString font("Arial,24,-1,255,50,0,0,0,0,0"), color("#000000");
    MetaItem mi;
    mi.updateText(last, QString(), font, color, float(position.x()), float(position.y()),
                  PageType, false /*rich text*/, true /*append*/);
}

} // namespace

QString PageInserts::selectPicture(const QString &current)
{
    const QFileInfo info(current);
    const QString file = QFileDialog::getOpenFileName(gui, QObject::tr("Select Picture"),
                                                      info.exists() ? info.absoluteFilePath() : QDir::currentPath(),
                                                      QObject::tr("Image Files (*.png *.jpg *.jpeg *.bmp)"));
    const QString folder = QDir::currentPath() + "/";
    return file.startsWith(folder, Qt::CaseInsensitive) ? "./" + file.mid(folder.size()) : file;
}

double PageInserts::scaleToFit(const QString &picture, const QSizeF &area)
{
    const QSize size = QPixmap(picture).size();
    return size.isEmpty() ? 0.0 : qMin(area.width() / size.width(), area.height() / size.height());
}

void PageInserts::addToMenu(QMenu &menu)
{
    menu.addSeparator();
    QMenu *add = menu.addMenu(QIcon(":/resources/addpicture.png"), QObject::tr("Add"));
    const auto action = [add](const QIcon &icon, const QString &text, const char *name, const QString &tip) {
        QAction *action = add->addAction(icon, text);
        action->setObjectName(name);
        action->setStatusTip(tip);
    };
    action(QIcon(":/resources/addpicture.png"), QObject::tr("Picture..."), PictureAction,
           QObject::tr("Select an image file and place it here"));
    action(QIcon(":/resources/addtext.png"), QObject::tr("Text Box..."), TextAction,
           QObject::tr("Enter a text and place it here"));
    action(shapeIcon(PageShape::Arrow), QObject::tr("Arrow"), ArrowAction,
           QObject::tr("Place an arrow that points here"));
    action(shapeIcon(PageShape::Rectangle), QObject::tr("Rectangle"), RectAction,
           QObject::tr("Place a rectangle here"));
    menu.addSeparator();
}

bool PageInserts::trigger(QAction *action, Page *page, const QPointF &scenePos)
{
    const QString name = action ? action->objectName() : QString();
    if (name != QLatin1String(PictureAction) && name != QLatin1String(TextAction) &&
        name != QLatin1String(ArrowAction) && name != QLatin1String(RectAction))
        return false;
    Where last;
    if (!lastLine(page, last)) {
        emit gui->messageSig(LOG_ERROR, QObject::tr("This page has no step for the new object."));
        return true;
    }
    const QSizeF pageSize(lpub->pageSize(page->meta.LPub.page, XX), lpub->pageSize(page->meta.LPub.page, YY));
    const QPointF position(scenePos.x() / pageSize.width(), scenePos.y() / pageSize.height());
    if (name == QLatin1String(PictureAction))
        addPicture(last, pageSize, position);
    else if (name == QLatin1String(ArrowAction))
        addShape(last, PageShape::Arrow, position);
    else if (name == QLatin1String(RectAction))
        addShape(last, PageShape::Rectangle, position);
    else
        addText(last, position);
    return true;
}
