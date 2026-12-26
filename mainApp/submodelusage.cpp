/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "submodelusage.h"

#include <QAction>
#include <QActionGroup>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QTimer>

#include <algorithm>

#include "imageoutline.h"
#include "lpub.h"
#include "metaitem.h"
#include "pagecount.h"
#include "paths.h"
#include "render.h"
#include "step.h"

/****************************************************************************
 * Images
 ***************************************************************************/

namespace {

QString writeColouredSubmodel(const QString &modelName, int colour, const QString &prefix,
                              QCryptographicHash &hash, QSet<QString> &written)
{
    const QString path = QDir::currentPath() + "/" + Paths::tmpDir + "/";
    const QString name = prefix + modelName.toLower();
    if (written.contains(name))
        return name;
    written.insert(name);

    // the submodels in the temporary folder do not have the lines that are ignored in images
    QStringList lines;
    QFile source(path + modelName.toLower());
    if (source.open(QFile::ReadOnly | QFile::Text))
        lines = QString::fromUtf8(source.readAll()).split('\n');
    else
        lines = lpub->ldrawFile.contents(modelName);

    for (QString &line : lines)
        line = SubmodelRender::colouredLine(line, colour, prefix, hash, written);

    const QByteArray content = lines.join('\n').toUtf8();
    hash.addData(content);
    QFile target(path + name);
    if (target.open(QFile::WriteOnly | QFile::Text))
        target.write(content);
    else
        emit gui->messageSig(LOG_ERROR, QObject::tr("Cannot write file %1: %2.").arg(target.fileName(), target.errorString()));
    return name;
}

} // namespace

QString SubmodelRender::colouredLine(const QString &line, int colour, const QString &prefix,
                                     QCryptographicHash &hash, QSet<QString> &written)
{
    QStringList tokens = SubmodelPages::tokens(line);
    if (tokens.size() < 8 || tokens[0] < QLatin1String("1") || tokens[0] > QLatin1String("5"))
        return line;
    tokens[1] = QString::number(colour);
    if (tokens.size() == 15 && tokens[0] == QLatin1String("1") && lpub->ldrawFile.isSubmodel(tokens[14]))
        tokens[14] = writeColouredSubmodel(tokens[14], colour, prefix, hash, written);
    return tokens.join(' ');
}

QImage SubmodelRender::mask(Step *step, const QString &addLine, const QStringList &parts, const QString &modelName,
                            FloatPairMeta &cameraAngles, const Meta &_meta, int nType)
{
    const bool nativeRenderer = Preferences::preferredRenderer == RENDERER_NATIVE;
    if (nativeRenderer && (!step || !step->viewerOptions))
        return QImage();

    // no settings that change the colours
    Meta meta = _meta;
    meta.LPub.studStyle.setValue(0);
    meta.LPub.autoEdgeColor.enable.setValue(false);
    const auto plain = [](auto &csi) {
        csi.studStyle.setValue(0);
        csi.autoEdgeColor.enable.setValue(false);
        csi.fadeSteps.enable.setValue(false);
        csi.fadeSteps.lpubFade.setValue(false);
        csi.highlightStep.enable.setValue(false);
        csi.highlightStep.lpubHighlight.setValue(false);
    };
    plain(meta.LPub.assem);
    plain(meta.LPub.callout.csi);
    plain(meta.LPub.multiStep.csi);

    const bool fadeSteps     = Preferences::enableFadeSteps;
    const bool highlightStep = Preferences::enableHighlightStep;
    Preferences::enableFadeSteps     = false;
    Preferences::enableHighlightStep = false;

    const QString name      = QStringLiteral("mono_outline");
    const QString tmpPath   = QDir::currentPath() + "/" + Paths::tmpDir;
    const QString assemPath = QDir::currentPath() + "/" + Paths::assemDir;
    QString imageName;
    int rc = 0;
    if (Render::useLDViewSCall()) {
        imageName = assemPath + "/" + name + ".png";
        QString file = QDir::toNativeSeparators(tmpPath + "/" + name + ".ldr");
        QFile::remove(imageName);
        rc = renderer->rotateParts(addLine, meta.rotStep, parts, file, modelName, cameraAngles, DT_DEFAULT, Options::MON);
        if (!rc)
            rc = renderer->renderCsi(addLine, QStringList(file), QStringList(name), imageName, meta, nType);
    } else {
        imageName = tmpPath + "/" + name + ".png";
        QFile::remove(imageName);
        if (nativeRenderer) {
            QString file = tmpPath + "/csi.ldr";
            rc = renderer->rotateParts(addLine, meta.rotStep, parts, file, modelName, cameraAngles, DT_DEFAULT, Options::MON);
        }
        if (!rc) {
            Step *currentStep = lpub->currentStep;
            NativeOptions options;
            if (nativeRenderer) {
                options = *step->viewerOptions;
                lpub->currentStep = step;
            }
            rc = renderer->renderCsi(addLine, parts, QStringList(name), imageName, meta, nType);
            if (nativeRenderer) {
                *step->viewerOptions = options;
                lpub->currentStep = currentStep;
            }
        }
    }

    Preferences::enableFadeSteps     = fadeSteps;
    Preferences::enableHighlightStep = highlightStep;

    const QImage image(rc ? QString() : imageName);
    return image.isNull() ? QImage() : ImageOutline::mask(image);
}

/****************************************************************************
 * Uses of submodels
 ***************************************************************************/

namespace {

/* The settings that apply to the assembly image of the step with the given line */
Meta metaOfStep(const QString &modelName, int lineNumber)
{
    Meta meta;
    const QString topModel = lpub->ldrawFile.topLevelFile();
    if (modelName.compare(topModel, Qt::CaseInsensitive) != 0) {
        const int end = SubmodelPages::firstContentLine(LDrawModelSource(&lpub->ldrawFile), topModel);
        for (int i = 0; i < end; i++) {
            Where here(topModel, i);
            QString line = lpub->ldrawFile.readLine(topModel, i);
            if (line.startsWith('0'))
                meta.parse(line, here, false);
        }
    }
    for (int i = 0; i < lpub->ldrawFile.size(modelName); i++) {
        Where here(modelName, i);
        QString line = lpub->ldrawFile.readLine(modelName, i);
        if (!line.startsWith('0'))
            continue;
        meta.parse(line, here, false);
        if (SubmodelPages::isStep(line)) {
            if (i >= lineNumber)
                break;
            meta.pop();
        }
    }
    return meta;
}

/* one arrow to every instance */
QStringList pointerLines(const SubmodelUsage &usage)
{
    Meta meta = metaOfStep(usage.modelName, usage.firstLine);
    MetaItem mi;
    QStringList result;
    for (int i = 0; i < usage.count; i++) {
        QString modelName = usage.modelName;
        const QPointF tip = mi.defaultPointerTip(meta, modelName, usage.firstLine, usage.submodel, i, usage.mirrored);
        result << QString("0 !LPUB CALLOUT POINTER CENTER 0 %1 %2 0 0 0 0 0 0 1").arg(tip.x()).arg(tip.y());
    }
    return result;
}

bool isCalloutLine(const QString &line)
{
    const QStringList tokens = SubmodelPages::tokens(line);
    return tokens.size() > 2 && tokens[0] == "0" && (tokens[1] == "!LPUB" || tokens[1] == "LPUB") && tokens[2] == "CALLOUT";
}

/* the pages of the submodel become steps in a callout */
void prepareCallout(const SubmodelUsage &usage)
{
    const QStringList lines = lpub->ldrawFile.contents(usage.submodel);
    for (int i = lines.size() - 1; i >= 0; i--) {
        const QStringList tokens = SubmodelPages::tokens(lines[i]);
        if (tokens.size() > 2 && tokens[0] == "0" && tokens[2] == "MULTI_STEP")
            gui->deleteLine(Where(usage.submodel, i));
    }
    Meta meta;
    MetaItem mi;
    meta.submodelStack << SubmodelStack(usage.modelName, usage.firstLine, 0);
    mi.nestCallouts(&meta, usage.submodel, usage.mirrored);
}

const char UsagesProperty[] = "submodelUsages";

/* Data of the actions */
struct UseAction
{
    QList<SubmodelUsage> usages;
    SubmodelUse use = SubmodelUsePlain;
    enum Type { SetUse, OutlineColour, OutlineThickness, GotoPages } type = SetUse;
};

} // namespace

Q_DECLARE_METATYPE(UseAction)

QString SubmodelUsages::name(SubmodelUse use)
{
    switch (use) {
    case SubmodelUsePlain:   return QObject::tr("No Marking");
    case SubmodelUseOutline: return QObject::tr("Outline");
    case SubmodelUseInset:   return QObject::tr("Inset With Arrow");
    case SubmodelUseSteps:   return QObject::tr("Building Steps In Callout");
    }
    return QString();
}

QString SubmodelUsages::title(const QString &submodel)
{
    return QFileInfo(submodel).completeBaseName();
}

QStringList SubmodelUsages::models()
{
    QStringList result;
    for (const QString &model : lpub->ldrawFile.subFileOrder())
        if (lpub->ldrawFile.isSubmodel(model))
            result << model;
    return result;
}

void SubmodelUsages::setUse(QList<SubmodelUsage> usages, SubmodelUse use)
{
    usages.erase(std::remove_if(usages.begin(), usages.end(),
                                [use](const SubmodelUsage &usage) { return usage.use == use; }), usages.end());
    if (usages.isEmpty())
        return;

    // change every model from bottom to top so the line numbers of the other uses stay valid
    std::sort(usages.begin(), usages.end(), [](const SubmodelUsage &a, const SubmodelUsage &b) {
        return a.modelName != b.modelName ? a.modelName < b.modelName : a.firstLine > b.firstLine;
    });

    QList<QStringList> pointers;
    if (use == SubmodelUseInset || use == SubmodelUseSteps)
        for (const SubmodelUsage &usage : usages)
            pointers << pointerLines(usage);

    keepPage();
    Gui::maxPages = -1;
    gui->beginMacro("submodelUse");
    QSet<QString> prepared;
    for (int i = 0; i < usages.size(); i++) {
        SubmodelUsage usage = usages[i];
        const QString model = usage.modelName;

        // remove the old callout, it may be shared with another submodel that was already changed
        if (usage.calloutTop >= 0 && isCalloutLine(lpub->ldrawFile.readLine(model, usage.calloutTop))) {
            int bottom = usage.calloutTop + 1;
            while (bottom < lpub->ldrawFile.size(model) - 1 &&
                   !lpub->ldrawFile.readLine(model, bottom).contains("CALLOUT END"))
                bottom++;
            for (int line = bottom; line >= usage.calloutTop; line--) {
                if (!isCalloutLine(lpub->ldrawFile.readLine(model, line)))
                    continue;
                gui->deleteLine(Where(model, line));
                usage.firstLine -= line < usage.firstLine;
                usage.lastLine  -= line < usage.lastLine;
            }
        }

        if (use == SubmodelUsePlain)
            continue;

        if (use == SubmodelUseSteps && !prepared.contains(usage.submodel)) {
            prepared.insert(usage.submodel);
            prepareCallout(usage);
        }

        QStringList after;
        if (use != SubmodelUseOutline)
            after << pointers[i];
        after << "0 !LPUB CALLOUT END";
        for (int k = after.size() - 1; k >= 0; k--)
            gui->appendLine(Where(model, usage.lastLine), after[k]);
        gui->insertLine(Where(model, usage.firstLine), use == SubmodelUseOutline ? "0 !LPUB CALLOUT BEGIN HIGHLIGHT" :
                                                       use == SubmodelUseInset   ? "0 !LPUB CALLOUT BEGIN ROTATED"
                                                                                 : "0 !LPUB CALLOUT BEGIN");
    }
    gui->endMacro();
}

void SubmodelUsages::gotoLine(const QString &modelName, int lineNumber)
{
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages()) {
        if (page.top <= lineNumber && lineNumber <= page.bottom &&
            structure.models()[page.model].modelName.compare(modelName, Qt::CaseInsensitive) == 0) {
            gui->cyclePageDisplay(page.number);
            return;
        }
    }
    emit gui->messageSig(LOG_WARNING, QObject::tr("There is no page that shows this part of %1.").arg(title(modelName)));
}

namespace {

struct KeptPage
{
    QString modelName;
    QString line;           // a part on the page
    int     occurrence = 0; // number of the same lines before it
} keptPage;

} // namespace

void SubmodelUsages::keepPage()
{
    keptPage = KeptPage();
    if (!Gui::pagesReady)
        return;
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages()) {
        if (page.number != Gui::displayPageNum)
            continue;
        const QString modelName = structure.models()[page.model].modelName;
        const QStringList lines = lpub->ldrawFile.contents(modelName);
        for (int i = page.top; i <= page.bottom && i < lines.size(); i++) {
            if (!lines[i].startsWith('1'))
                continue;
            const bool unique = lines.count(lines[i]) == 1;
            if (keptPage.line.isEmpty() || unique) {
                keptPage.modelName  = modelName;
                keptPage.line       = lines[i];
                keptPage.occurrence = int(lines.mid(0, i).count(lines[i]));
            }
            if (unique)         // found again wherever it is moved
                break;
        }
    }
}

void SubmodelUsages::showKeptPage()
{
    if (PageCount::isDrawing()) {
        QTimer::singleShot(20, gui, []() { showKeptPage(); });
        return;
    }
    const KeptPage kept = keptPage;
    keptPage = KeptPage();
    if (kept.line.isEmpty() || !Gui::pagesReady)
        return;
    const QStringList lines = lpub->ldrawFile.contents(kept.modelName);
    int line = -1;
    for (int i = 0; i <= kept.occurrence; i++)
        if ((line = int(lines.indexOf(kept.line, line + 1))) < 0)
            return;
    const PageStructure &structure = lpub->ldrawFile.pageStructure;
    for (const PageStructure::Page &page : structure.pages()) {
        if (page.top <= line && line <= page.bottom &&
            structure.models()[page.model].modelName.compare(kept.modelName, Qt::CaseInsensitive) == 0) {
            if (page.number != Gui::displayPageNum)
                gui->cyclePageDisplay(page.number);
            return;
        }
    }
}

void SubmodelUsages::addActions(QMenu &menu, const QList<SubmodelUsage> &usages)
{
    if (usages.isEmpty())
        return;
    QActionGroup *group = new QActionGroup(&menu);
    const char *hints[] = {
        QT_TRANSLATE_NOOP("QObject", "The submodel looks like all other parts"),
        QT_TRANSLATE_NOOP("QObject", "Draw a line around the submodel in the assembly image"),
        QT_TRANSLATE_NOOP("QObject", "Show an image of the submodel with an arrow to its position"),
        QT_TRANSLATE_NOOP("QObject", "Show the building steps of the submodel in a callout instead of on own pages")
    };
    for (SubmodelUse use : { SubmodelUsePlain, SubmodelUseOutline, SubmodelUseInset, SubmodelUseSteps }) {
        QAction *action = menu.addAction(name(use));
        action->setActionGroup(group);
        action->setCheckable(true);
        action->setChecked(std::all_of(usages.begin(), usages.end(),
                                       [use](const SubmodelUsage &usage) { return usage.use == use; }));
        action->setStatusTip(QObject::tr(hints[use]));
        UseAction data;
        data.usages = usages;
        data.use    = use;
        action->setProperty(UsagesProperty, QVariant::fromValue(data));
    }
}

void SubmodelUsages::addToMenu(QMenu &menu, const QString &modelName, int top, int bottom)
{
    const LDrawModelSource source(&lpub->ldrawFile);
    const QList<SubmodelUsage> usages = SubmodelPages::usages(source, modelName, top, bottom + 1);
    if (usages.isEmpty())
        return;

    QStringList submodels;
    for (const SubmodelUsage &usage : usages)
        if (!submodels.contains(usage.submodel, Qt::CaseInsensitive))
            submodels << usage.submodel;

    const auto addAction = [](QMenu *target, const QString &text, UseAction::Type type, const QList<SubmodelUsage> &list) {
        QAction *action = target->addAction(text);
        UseAction data;
        data.usages = list;
        data.type   = type;
        action->setProperty(UsagesProperty, QVariant::fromValue(data));
    };

    for (const QString &submodel : submodels) {
        QMenu *sub = menu.addMenu(QIcon(":/resources/convertcallout.png"), QObject::tr("Show Submodel %1 As").arg(title(submodel)));
        QList<SubmodelUsage> here;
        for (const SubmodelUsage &usage : usages)
            if (usage.submodel.compare(submodel, Qt::CaseInsensitive) == 0)
                here << usage;
        addActions(*sub, here);

        const QList<SubmodelUsage> all = SubmodelPages::allUsages(source, models(), submodel);
        sub->addSeparator();
        if (all.size() > here.size()) {
            QMenu *allMenu = sub->addMenu(QObject::tr("All %1 Places With This Submodel").arg(all.size()));
            addActions(*allMenu, all);
        }
        if (std::any_of(here.begin(), here.end(), [](const SubmodelUsage &u) { return u.use == SubmodelUseOutline; })) {
            addAction(sub, QObject::tr("Outline Color..."),     UseAction::OutlineColour,    here);
            addAction(sub, QObject::tr("Outline Thickness..."), UseAction::OutlineThickness, here);
        }
        if (std::any_of(here.begin(), here.end(), [](const SubmodelUsage &u) { return u.use != SubmodelUseSteps; }))
            addAction(sub, QObject::tr("Go To Its Pages"), UseAction::GotoPages, here);
    }
}

bool SubmodelUsages::trigger(QAction *action)
{
    if (!action || !action->property(UsagesProperty).isValid())
        return false;
    const UseAction data = action->property(UsagesProperty).value<UseAction>();
    const SubmodelUsage usage = data.usages.first();

    if (data.type == UseAction::SetUse) {
        setUse(data.usages, data.use);
    } else if (data.type == UseAction::GotoPages) {
        const PageStructure &structure = lpub->ldrawFile.pageStructure;
        for (const PageStructure::Page &page : structure.pages()) {
            const PageStructure::Model &model = structure.models()[page.model];
            if (model.modelName.compare(usage.submodel, Qt::CaseInsensitive) == 0 && model.mirrored == usage.mirrored) {
                gui->cyclePageDisplay(page.number);
                break;
            }
        }
    } else {
        // the commands are added at the top of the step
        Meta meta = metaOfStep(usage.modelName, usage.firstLine);
        Where top(usage.modelName, usage.firstLine), bottom(usage.modelName, usage.lastLine);
        while (top.lineNumber > 0 && !SubmodelPages::isStep(lpub->ldrawFile.readLine(top.modelName, top.lineNumber)))
            top.lineNumber--;
        if (!top.lineNumber)
            top.lineNumber = qMax(0, SubmodelPages::firstContentLine(LDrawModelSource(&lpub->ldrawFile), usage.modelName) - 1);
        MetaItem mi;
        if (data.type == UseAction::OutlineColour)
            mi.changeColor(top, bottom, &meta.LPub.submodelOutline.color);
        else
            mi.changeFloat(QObject::tr("Outline Thickness"), QObject::tr("Millimeters"), top, bottom,
                           &meta.LPub.submodelOutline.thickness);
    }
    return true;
}
