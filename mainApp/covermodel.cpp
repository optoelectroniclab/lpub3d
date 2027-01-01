/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "covermodel.h"

#include <QAction>
#include <QIcon>
#include <QMenu>
#include <QRegularExpression>

#include "lpub.h"
#include "lpub_object.h"
#include "maincolor.h"
#include "metaitem.h"
#include "ranges.h"
#include "submodelitem.h"

namespace {

const char ModelFile[] = "MODEL";
const char ActionName[] = "coverModelAct";

/* the part of the page that the model fills */
const double FillWidth  = 0.86;
const double FillHeight = 0.72;     // space for a title

const SubModel *renderedModel = nullptr;

} // namespace

const SubModel *CoverModel::rendered()
{
    return renderedModel;
}

bool CoverModel::isModel(const QString &imageFile)
{
    return imageFile == QLatin1String(ModelFile);
}

QStringList CoverModel::lines()
{
    return { QString("0 !LPUB PAGE DOCUMENT_COVER_IMAGE FILE LOCAL \"%1\"").arg(QLatin1String(ModelFile)),
             QString("0 !LPUB PAGE DOCUMENT_COVER_IMAGE DISPLAY LOCAL TRUE") };
}

QString CoverModel::render(Page *page)
{
    SubModel model;
    model.steps = page;
    model.parentRelativeType = PageType;

    QString modelName = lpub->ldrawFile.topLevelFile();
    model.setSubModel(modelName, page->meta, MainColor::code());

    // seen like the steps, the renderer uses the settings of the page
    AssemMeta &assem = page->meta.LPub.assem;
    SubModelMeta &pageSettings = page->meta.LPub.subModel;
    const SubModelMeta oldSettings = pageSettings;
    for (SubModelMeta *settings : { &model.subModelMeta, &pageSettings }) {
        settings->cameraAngles.setValue(assem.cameraAngles.value());
        settings->cameraFoV.setValue(assem.cameraFoV.value());
        settings->showStepNum.setValue(0);
    }

    const QSizeF area(FillWidth  * lpub->pageSize(page->meta.LPub.page, XX),
                      FillHeight * lpub->pageSize(page->meta.LPub.page, YY));
    renderedModel = &model;
    const bool ok = model.renderToFit(&page->meta, area);
    renderedModel = nullptr;
    pageSettings.cameraAngles.setValue(CameraAnglesMeta(oldSettings.cameraAngles).value());
    pageSettings.cameraFoV.setValue(FloatMeta(oldSettings.cameraFoV).value());
    pageSettings.showStepNum.setValue(IntMeta(oldSettings.showStepNum).value());
    if (!ok)
        emit gui->messageSig(LOG_ERROR, QObject::tr("The image of the complete model for the cover page could not be created."));
    return ok ? model.imageName : QString();
}

void CoverModel::addToMenu(QMenu &menu, Page *page)
{
    if (!page->frontCover || !page->meta.LPub.page.coverImage.file.value().isEmpty())
        return;
    QAction *action = menu.addAction(QIcon(":/resources/insertcoverpage.png"), QObject::tr("Show Complete Model"));
    action->setObjectName(ActionName);
    action->setStatusTip(QObject::tr("Show an image of the complete model on this cover page"));
}

bool CoverModel::trigger(QAction *action, Page *page)
{
    if (!action || action->objectName() != QLatin1String(ActionName))
        return false;
    Q_UNUSED(page)
    const QString modelName = lpub->ldrawFile.topLevelFile();
    const QStringList file = lpub->ldrawFile.contents(modelName);
    static const QRegularExpression coverRx("^\\s*0\\s+!?LPUB\\s+INSERT\\s+COVER_PAGE(?:\\s+FRONT)?\\s*$");
    static const QRegularExpression imageRx("^\\s*0\\s+!?LPUB\\s+PAGE\\s+DOCUMENT_COVER_IMAGE\\s+(?:FILE|DISPLAY)\\s+LOCAL\\s");
    static const QRegularExpression stepRx("^\\s*0\\s+(?:ROT)?STEP\\b");
    const int cover = int(file.indexOf(coverRx));
    if (cover < 0)
        return true;
    int end = cover + 1;
    while (end < file.size() && !file[end].contains(stepRx))
        end++;

    MetaItem mi;
    mi.beginMacro("CoverModel");
    for (int i = end - 1; i > cover; i--)
        if (file[i].contains(imageRx))
            mi.deleteMeta(Where(modelName, i));
    const QStringList newLines = lines();
    for (int i = 0; i < newLines.size(); i++)
        mi.insertMeta(Where(modelName, cover + 1 + i), newLines[i]);
    mi.endMacro();
    return true;
}
