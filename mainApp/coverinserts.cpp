/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "coverinserts.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QRegularExpression>

#include "lpub.h"
#include "lpub_object.h"
#include "metaitem.h"
#include "ranges.h"

namespace {

const char PictureAction[] = "coverAddPictureAct";
const char TextAction[]    = "coverAddTextAct";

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

void addPicture(const Where &last, const QSizeF &pageSize, QPointF position)
{
    const QString picture = CoverInserts::selectPicture();
    if (picture.isEmpty())
        return;
    const double scale = CoverInserts::scaleToFit(picture, pageSize * PictureSize);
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
    mi.beginMacro("AddCoverPicture");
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

QString CoverInserts::selectPicture(const QString &current)
{
    const QFileInfo info(current);
    const QString file = QFileDialog::getOpenFileName(gui, QObject::tr("Select Picture"),
                                                      info.exists() ? info.absoluteFilePath() : QDir::currentPath(),
                                                      QObject::tr("Image Files (*.png *.jpg *.jpeg *.bmp)"));
    const QString folder = QDir::currentPath() + "/";
    return file.startsWith(folder, Qt::CaseInsensitive) ? "./" + file.mid(folder.size()) : file;
}

double CoverInserts::scaleToFit(const QString &picture, const QSizeF &area)
{
    const QSize size = QPixmap(picture).size();
    return size.isEmpty() ? 0.0 : qMin(area.width() / size.width(), area.height() / size.height());
}

void CoverInserts::addToMenu(QMenu &menu, Page *page)
{
    if (!page->coverPage)
        return;
    menu.addSeparator();
    QAction *action = menu.addAction(QIcon(":/resources/addpicture.png"), QObject::tr("Add Picture..."));
    action->setObjectName(PictureAction);
    action->setStatusTip(QObject::tr("Select an image file and place it here"));
    action = menu.addAction(QIcon(":/resources/addtext.png"), QObject::tr("Add Text Box..."));
    action->setObjectName(TextAction);
    action->setStatusTip(QObject::tr("Enter a text and place it here"));
    menu.addSeparator();
}

bool CoverInserts::trigger(QAction *action, Page *page, const QPointF &scenePos)
{
    const QString name = action ? action->objectName() : QString();
    if (name != QLatin1String(PictureAction) && name != QLatin1String(TextAction))
        return false;
    Where last;
    if (!lastCoverLine(page, last))
        return true;
    const QSizeF pageSize(lpub->pageSize(page->meta.LPub.page, XX), lpub->pageSize(page->meta.LPub.page, YY));
    const QPointF position(scenePos.x() / pageSize.width(), scenePos.y() / pageSize.height());
    if (name == QLatin1String(PictureAction))
        addPicture(last, pageSize, position);
    else
        addText(last, position);
    return true;
}
