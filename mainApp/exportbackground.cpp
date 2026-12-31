/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "exportbackground.h"
#include "backgrounditem.h"
#include "declarations.h"

#include <QButtonGroup>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

namespace {

QString pageKey(bool print)
{
    return QString("%1/%2").arg(DEFAULTS, print ? "PrintWhitePage" : "ExportWhitePage");
}

QString boxesKey(bool print)
{
    return QString("%1/%2").arg(DEFAULTS, print ? "PrintWhiteBoxes" : "ExportWhiteBoxes");
}

} // namespace

ExportBackground::Choice ExportBackground::saved(bool print)
{
    const QSettings settings;
    if (settings.value(boxesKey(print), false).toBool())
        return AllWhite;
    return settings.value(pageKey(print), false).toBool() ? WhitePage : AsInDocument;
}

void ExportBackground::apply(Choice choice, bool print)
{
    BackgroundItem::exportWhitePage  = choice != AsInDocument;
    BackgroundItem::exportWhiteBoxes = choice == AllWhite;
    QSettings settings;
    settings.setValue(pageKey(print), BackgroundItem::exportWhitePage);
    settings.setValue(boxesKey(print), BackgroundItem::exportWhiteBoxes);
}

void ExportBackground::reset()
{
    BackgroundItem::exportWhitePage  = false;
    BackgroundItem::exportWhiteBoxes = false;
}

ExportBackground::Box::Box(bool print, QWidget *parent) :
    QGroupBox(QObject::tr("Background"), parent),
    mWhitePage(new QRadioButton(QObject::tr("White page, insets keep their background color"), this)),
    mAllWhite(new QRadioButton(QObject::tr("Everything white, including insets"), this))
{
    QRadioButton *document = new QRadioButton(QObject::tr("As in the document"), this);
    document->setToolTip(QObject::tr("Use the background colors and images of the document."));
    mWhitePage->setToolTip(QObject::tr("Use a white page, e.g. to save ink. Parts lists, callouts and other insets are not changed.<br>The document itself is not changed."));
    mAllWhite->setToolTip(QObject::tr("Use white for the page, parts lists, callouts, bill of materials, submodel previews, rotate icons and part labels.<br>The document itself is not changed."));

    // without a group, radio buttons of a surrounding box and these switch each other off
    QButtonGroup *group = new QButtonGroup(this);
    group->addButton(document);
    group->addButton(mWhitePage);
    group->addButton(mAllWhite);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(document);
    layout->addWidget(mWhitePage);
    layout->addWidget(mAllWhite);

    const Choice choice = saved(print);
    (choice == AllWhite ? mAllWhite : choice == WhitePage ? mWhitePage : document)->setChecked(true);
}

ExportBackground::Choice ExportBackground::Box::choice() const
{
    return mAllWhite->isChecked() ? AllWhite : mWhitePage->isChecked() ? WhitePage : AsInDocument;
}
