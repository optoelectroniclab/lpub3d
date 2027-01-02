/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "submodelusage.h"
#include "detailimage.h"

#include <QAction>
#include <QActionGroup>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QTimer>

#include <algorithm>

#include "imageoutline.h"
#include "calloutbackgrounditem.h"
#include "csiitem.h"
#include "pli.h"
#include "rotateiconitem.h"
#include "submodelitem.h"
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
    const DetailImage::Pause pause;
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
    if (image.isNull())
        return QImage();
    QImage result = ImageOutline::mask(image);
    result.setText(PartMarks::TextKey, image.text(PartMarks::TextKey));     // the area can be different from the assembly image
    return result;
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

/*
 * The image of the complete submodel at its first step has two switches: one for single steps and one for
 * step groups. Here they are always set together.
 */
enum PreviewSwitch { PreviewOfStep, PreviewOfGroup };

/* 1 or 0 for a command that switches the image on or off, otherwise -1 */
int previewCommand(const QString &line, PreviewSwitch type, bool global)
{
    QStringList tokens = SubmodelPages::tokens(line);
    if (tokens.size() < 5 || tokens[0] != "0" || (tokens[1] != "!LPUB" && tokens[1] != "LPUB") ||
        (tokens[2] == "MULTI_STEP") != (type == PreviewOfGroup))
        return -1;
    if (type == PreviewOfGroup)
        tokens.removeAt(2);
    if (tokens[2] != "SUBMODEL_DISPLAY" || tokens.value(3) != "SHOW" || tokens.contains("GLOBAL") != global)
        return -1;
    return tokens.last() == "TRUE";
}

bool previewDefault(PreviewSwitch type)
{
    return type == PreviewOfGroup || Preferences::showSubmodels;
}

bool previewOfAll(PreviewSwitch type)
{
    bool show = previewDefault(type);
    for (const QString &line : lpub->ldrawFile.contents(lpub->ldrawFile.topLevelFile())) {
        const int value = previewCommand(line, type, true);
        if (value >= 0)
            show = value;
    }
    return show;
}

bool previewOf(const QString &modelName)
{
    // the lines of the first step
    const QStringList lines = lpub->ldrawFile.contents(modelName);
    int end = 0;
    while (end < lines.size() && !SubmodelPages::isStep(lines[end]))
        end++;
    PreviewSwitch type = PreviewOfStep;
    for (int i = 0; i < end; i++)
        if (SubmodelPages::tokens(lines[i]).mid(2) == QStringList({ "MULTI_STEP", "BEGIN" }))
            type = PreviewOfGroup;
    bool show = previewOfAll(type);
    for (int i = 0; i < end; i++) {
        const int value = previewCommand(lines[i], type, false);
        if (value >= 0)
            show = value;
    }
    return show;
}

/* an empty name is for all submodels */
void setPreview(const QString &submodel, bool show)
{
    const bool all = submodel.isEmpty();
    const QString modelName = all ? lpub->ldrawFile.topLevelFile() : submodel;
    gui->beginMacro("submodelPreview");
    for (PreviewSwitch type : { PreviewOfStep, PreviewOfGroup }) {
        const QStringList lines = lpub->ldrawFile.contents(modelName);
        for (int i = int(lines.size()) - 1; i >= 0; i--)
            if (previewCommand(lines[i], type, all) >= 0)
                gui->deleteLine(Where(modelName, i));
        if ((all ? previewDefault(type) : previewOfAll(type)) != show)
            gui->insertLine(Where(modelName, SubmodelPages::firstContentLine(LDrawModelSource(&lpub->ldrawFile), modelName)),
                            QString("0 !LPUB %1SUBMODEL_DISPLAY SHOW %2 %3").arg(type == PreviewOfGroup ? "MULTI_STEP " : "",
                                                                                 all ? "GLOBAL" : "LOCAL", show ? "TRUE" : "FALSE"));
    }
    gui->endMacro();
}

const char UsagesProperty[] = "submodelUsages";

/* Data of the actions */
struct UseAction
{
    QList<SubmodelUsage> usages;
    SubmodelUse use = SubmodelUsePlain;
    enum Type { SetUse, OutlineColour, OutlineThickness, GotoPages, PreviewSubmodel, PreviewAll } type = SetUse;
    QString model;          // for the preview
    bool    show = false;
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

bool SubmodelUsages::applyEdits(const QList<LineEdit> &edits, const QString &name)
{
    if (edits.isEmpty())
        return false;
    keepPage();
    Gui::maxPages = -1;
    gui->beginMacro(name);
    for (const LineEdit &edit : edits) {
        const Where here(edit.modelName, edit.lineNumber);
        switch (edit.type) {
        case LineEdit::Insert:  gui->insertLine(here, edit.line);  break;
        case LineEdit::Replace: gui->replaceLine(here, edit.line); break;
        case LineEdit::Delete:  gui->deleteLine(here);             break;
        }
    }
    gui->endMacro();
    return true;
}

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

void SubmodelUsages::placePreviews(QGraphicsItem *page)
{
    QList<QGraphicsItem *> items = page->childItems();
    for (int i = 0; i < items.size(); i++)          // the list gets longer
        items << items[i]->childItems();
    const auto area = [page](const QGraphicsItem *item) { return item->mapRectToItem(page, item->boundingRect()); };

    for (QGraphicsItem *item : items) {
        SubModelBackgroundItem *preview = dynamic_cast<SubModelBackgroundItem *>(item);
        if (!preview || !preview->subModel || preview->parentRelativeType != StepGroupType ||
            !preview->subModel->step || preview->subModel->hasPlacement())
            continue;

        QList<QRectF> used;
        for (QGraphicsItem *other : items)
            if (preview->isAncestorOf(other))
                continue;
            else if (dynamic_cast<CsiItem *>(other) || dynamic_cast<PliBackgroundItem *>(other) || dynamic_cast<QGraphicsTextItem *>(other) ||
                dynamic_cast<CalloutBackgroundItem *>(other) || dynamic_cast<RotateIconItem *>(other))
                used << area(other);

        const qreal gap = 10.0, step = 10.0;
        const QRectF pageArea = page->boundingRect().adjusted(gap, gap, -gap, -gap);
        const QRectF now = area(preview);
        QPointF best = now.topLeft();
        qreal bestCovered = -1.0, bestDistance = 0.0;
        for (qreal y = pageArea.top(); y + now.height() <= pageArea.bottom(); y += step) {
            for (qreal x = pageArea.left(); x + now.width() <= pageArea.right(); x += step) {
                const QRectF here(QPointF(x, y), now.size());
                const QRectF withGap = here.adjusted(-gap / 2, -gap / 2, gap / 2, gap / 2);
                qreal covered = 0.0;
                for (const QRectF &rect : used) {
                    const QRectF common = rect & withGap;
                    covered += common.width() * common.height();
                }
                const qreal distance = QLineF(here.topLeft(), now.topLeft()).length();
                if (bestCovered < 0.0 || covered < bestCovered || (covered == bestCovered && distance < bestDistance)) {
                    best         = here.topLeft();
                    bestCovered  = covered;
                    bestDistance = distance;
                }
            }
        }

        // the offset is saved when the image is dragged
        const QPointF shift = best - now.topLeft();
        const qreal *size = preview->subModel->relativeToSize;
        if (size[0] <= 0 || size[1] <= 0)
            continue;
        PlacementData data = preview->placement.value();
        data.offsets[0] += float(shift.x() / size[0]);
        data.offsets[1] += float(shift.y() / size[1]);
        preview->placement.setValue(data);
        preview->QGraphicsItem::setPos(preview->pos() + shift);
    }
}

void SubmodelUsages::hidePreview(const QString &modelName)
{
    setPreview(modelName, false);
}

void SubmodelUsages::addPreviewToMenu(QMenu &menu, const QString &modelName)
{
    const QStringList submodels = models();
    const QString top = lpub->ldrawFile.topLevelFile();
    if (std::none_of(submodels.begin(), submodels.end(), [&top](const QString &name) { return name.compare(top, Qt::CaseInsensitive) != 0; }))
        return;
    QMenu *sub = menu.addMenu(QIcon(":/resources/convertcallout.png"), QObject::tr("Show Complete Submodel at Its Start"));
    const auto addAction = [sub](const QString &text, const QString &hint, UseAction::Type type, const QString &model, bool shown) {
        QAction *action = sub->addAction(text);
        action->setCheckable(true);
        action->setChecked(shown);
        action->setStatusTip(hint);
        UseAction data;
        data.type  = type;
        data.model = model;
        data.show  = !shown;
        action->setProperty(UsagesProperty, QVariant::fromValue(data));
    };
    if (modelName.compare(top, Qt::CaseInsensitive) != 0)
        addAction(QObject::tr("For %1").arg(title(modelName)), QObject::tr("Show an image of the complete submodel on the page with its first step"),
                  UseAction::PreviewSubmodel, modelName, previewOf(modelName));
    addAction(QObject::tr("For All Submodels"), QObject::tr("Show an image of the complete submodel on the page with the first step of every submodel"),
              UseAction::PreviewAll, QString(), previewOfAll(PreviewOfStep) && previewOfAll(PreviewOfGroup));
}

bool SubmodelUsages::trigger(QAction *action)
{
    if (!action || !action->property(UsagesProperty).isValid())
        return false;
    const UseAction data = action->property(UsagesProperty).value<UseAction>();
    if (data.type == UseAction::PreviewSubmodel || data.type == UseAction::PreviewAll) {
        setPreview(data.model, data.show);
        return true;
    }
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
