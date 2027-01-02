/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "submodelpages.h"
#include "stepnumbering.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <functional>

namespace {

QString trText(const char *text)
{
    return QCoreApplication::translate("SubmodelPages", text);
}

bool matches(const QString &line, const char *pattern)
{
    return QRegularExpression(QLatin1String(pattern)).match(line).hasMatch();
}

/* arguments of an LPub command, e.g. { CALLOUT, BEGIN }, empty for other lines */
QStringList lpubArguments(const QString &line)
{
    const QStringList argv = SubmodelPages::tokens(line);
    if (argv.size() < 3 || argv[0] != QLatin1String("0") ||
        (argv[1] != QLatin1String("!LPUB") && argv[1] != QLatin1String("LPUB")))
        return QStringList();
    return argv.mid(2);
}

bool startsWith(const QStringList &argv, std::initializer_list<const char *> values)
{
    int i = 0;
    for (const char *value : values)
        if (i >= argv.size() || argv[i++] != QLatin1String(value))
            return false;
    return true;
}

/*
 * Follows the lines of a model in the way pages are counted: submodels in ignored parts,
 * display model steps and called out submodels have no pages.
 */
class PageLineFilter
{
public:
    /* returns true if the line may add pages of a submodel */
    bool next(const QString &line)
    {
        if (line.startsWith(QLatin1Char('1')))
            return !mCallout && !mIgnore && !mDisplayModel;
        if (SubmodelPages::isStep(line)) {
            mDisplayModel = false;
            return false;
        }
        const QStringList argv = lpubArguments(line);
        if (argv.isEmpty())
            return false;
        if (startsWith(argv, {"CALLOUT", "BEGIN"}))
            mCallout = argv.size() == 2;
        else if (startsWith(argv, {"CALLOUT", "END"}))
            mCallout = false;
        else if (startsWith(argv, {"PART", "BEGIN", "IGN"}))
            mIgnore = true;
        else if (startsWith(argv, {"PART", "END"}))
            mIgnore = false;
        else if (startsWith(argv, {"INSERT", "DISPLAY_MODEL"}))
            mDisplayModel = true;
        return argv[0] == QLatin1String("SUBMODEL_PAGES");
    }

private:
    bool mCallout      = false;
    bool mIgnore       = false;
    bool mDisplayModel = false;
};

} // namespace

/****************************************************************************
 * Lines
 ***************************************************************************/

int StepNumbering::numberInLine(const QString &line)
{
    static const QRegularExpression setting("^\\s*0\\s+!?LPUB\\s+SET_STEP_NUMBER\\s+(?:(?:LOCAL|GLOBAL)\\s+)?(\\d+)\\s*$");
    const QRegularExpressionMatch match = setting.match(line);
    return match.hasMatch() ? match.captured(1).toInt() : -1;
}

QStringList SubmodelPages::tokens(const QString &line)
{
    QStringList result;
    const QString text = line.trimmed();
    const bool part = text.startsWith(QLatin1String("1 ")) || text.startsWith(QLatin1String("1\t"));
    int i = 0;
    while (i < text.size()) {
        while (i < text.size() && text[i].isSpace())
            i++;
        if (i >= text.size())
            break;
        if (part && result.size() == 14) {      // file names may contain spaces
            result << text.mid(i);
            break;
        }
        int end;
        if (text[i] == QLatin1Char('"') && (end = text.indexOf(QLatin1Char('"'), i + 1)) > 0) {
            result << text.mid(i + 1, end - i - 1);
            i = end + 1;
        } else {
            end = i;
            while (end < text.size() && !text[end].isSpace())
                end++;
            result << text.mid(i, end - i);
            i = end;
        }
    }
    // previously hidden parts
    if (result.size() > 2 && result[0] == QLatin1String("0") && result[1] == QLatin1String("GHOST"))
        return tokens(text.mid(text.indexOf(QLatin1String("GHOST")) + 5));
    return result;
}

bool SubmodelPages::isMirrored(const QStringList &t)
{
    if (t.size() != 15)
        return false;
    double m[9];
    for (int i = 0; i < 9; i++)
        m[i] = t[i + 5].toDouble();
    const double det = m[0] * (m[4] * m[8] - m[5] * m[7])
                     - m[1] * (m[3] * m[8] - m[5] * m[6])
                     + m[2] * (m[3] * m[7] - m[4] * m[6]);
    return det < 0;
}

bool SubmodelPages::parseCommand(const QString &line, QString &submodel, bool &mirrored)
{
    if (!line.contains(QLatin1String("SUBMODEL_PAGES")))
        return false;
    const QStringList argv = lpubArguments(line);
    if (argv.size() < 2 || argv[0] != QLatin1String("SUBMODEL_PAGES"))
        return false;
    mirrored = argv.size() > 2 && argv[1] == QLatin1String("MIRRORED");
    submodel = argv.mid(mirrored ? 2 : 1).join(QLatin1Char(' '));
    return !submodel.isEmpty();
}

QString SubmodelPages::command(const QString &submodel, bool mirrored)
{
    return QString("0 !LPUB SUBMODEL_PAGES %1\"%2\"")
            .arg(mirrored ? QLatin1String("MIRRORED ") : QLatin1String(""), submodel);
}

bool SubmodelPages::isStep(const QString &line)
{
    if (!line.contains(QLatin1String("STEP")))
        return false;
    static const QRegularExpression rx(QStringLiteral("^\\s*0\\s+(STEP|ROTSTEP)\\b"));
    return rx.match(line).hasMatch();
}

int SubmodelPages::endOfContent(const QStringList &lines)
{
    int end = lines.size();
    while (end > 0 && (lines[end - 1].trimmed().isEmpty() || matches(lines[end - 1], "^\\s*0\\s+NOFILE\\b")))
        end--;
    return end;
}

int SubmodelPages::firstContentLine(const ModelSource &source, const QString &modelName)
{
    const QStringList lines = source.lines(modelName);
    const int end = endOfContent(lines);
    int first = 0;
    for (int i = 0; i < end; i++) {
        const QString line = lines[i].trimmed();
        const QStringList argv = lpubArguments(line);
        if (line.startsWith(QLatin1Char('0')) && !isStep(line)) {
            if (argv.isEmpty()) {
                // title, author, comments, !LDRAW_ORG, but not e.g. BUFEXCHG or GROUP
                if (matches(line, "^0\\s+(BUFEXCHG|GHOST|GROUP|MLCAD|SYNTH|!?LEOCAD|!?LDCAD|!?TEXMAP|CLEAR)\\b"))
                    break;
                first = i + 1;
                continue;
            }
            if (argv.contains(QLatin1String("GLOBAL")) ||
                matches(argv[0], "^(START_(PAGE|STEP)_NUMBER|.*_ENABLED|CONTINUOUS_STEP_NUMBERS|"
                                 "CONSOLIDATE_INSTANCE_COUNT.*)$")) {
                first = i + 1;
                continue;
            }
        } else if (line.isEmpty()) {
            continue;
        }
        break;
    }
    return first;
}

/****************************************************************************
 * Uses of submodels
 ***************************************************************************/

QList<SubmodelUsage> SubmodelPages::usages(const ModelSource &source, const QString &modelName, int first, int last)
{
    QList<SubmodelUsage> result;
    const QStringList lines = source.lines(modelName);
    last = qMin(last, int(lines.size()));

    SubmodelUse use = SubmodelUsePlain;
    int calloutTop = -1;
    bool ignore = false;
    bool open = false;      // the last result may get more submodels

    for (int i = qMax(0, first); i < last; i++) {
        const QString line = lines[i].trimmed();
        if (isStep(line)) {
            open = false;
            continue;
        }
        const QStringList argv = lpubArguments(line);
        if (startsWith(argv, {"CALLOUT", "BEGIN"})) {
            use = argv.size() == 2                           ? SubmodelUseSteps
                : argv[2] == QLatin1String("HIGHLIGHT")      ? SubmodelUseOutline
                                                             : SubmodelUseInset;
            calloutTop = i;
            open = false;
        } else if (startsWith(argv, {"CALLOUT", "END"})) {
            for (SubmodelUsage &usage : result)
                if (calloutTop >= 0 && usage.calloutTop == calloutTop)
                    usage.calloutBottom = i;
            use = SubmodelUsePlain;
            calloutTop = -1;
            open = false;
        } else if (startsWith(argv, {"PART", "BEGIN", "IGN"})) {
            ignore = true;
            open = false;
        } else if (startsWith(argv, {"PART", "END"})) {
            ignore = false;
        } else if (!argv.isEmpty()) {
            if (calloutTop < 0)
                open = false;
        } else if (line.startsWith(QLatin1Char('1')) && !ignore) {
            const QStringList part = tokens(line);
            if (part.size() != 15 || !source.isSubmodel(part[14]))
                continue;
            const bool mirrored = isMirrored(part);
            if (open && result.last().submodel == part[14] && result.last().mirrored == mirrored) {
                result.last().lastLine = i;
                result.last().count++;
            } else {
                SubmodelUsage usage;
                usage.modelName  = modelName;
                usage.submodel   = part[14];
                usage.mirrored   = mirrored;
                usage.use        = use;
                usage.firstLine  = usage.lastLine = i;
                usage.count      = 1;
                usage.calloutTop = calloutTop;
                result << usage;
                open = true;
            }
        }
    }

    // an unterminated callout cannot be changed
    for (SubmodelUsage &usage : result)
        if (usage.calloutBottom < 0)
            usage.calloutTop = -1;

    return result;
}

SubmodelPages::PageContent SubmodelPages::pageContent(const ModelSource &source, const QString &modelName, int top, int bottom)
{
    PageContent content;
    const QStringList lines = source.lines(modelName);
    const int last = qMin(bottom, int(lines.size()) - 1);
    bool parts = false, page = false;
    int number = 1, newNumber = -1;     // of the current step
    const auto countStep = [&] (bool inPage) {
        if (newNumber >= 0)
            number = newNumber;
        newNumber = -1;
        if (inPage) {
            if (!content.steps++)
                content.firstStep = number;
            content.lastStep = number;
        }
        number++;
    };
    for (int i = 0; i <= last; i++) {
        const QString line = lines[i].trimmed();
        if (line.isEmpty())
            continue;
        bool end = false;
        if (line[0] >= QLatin1Char('1') && line[0] <= QLatin1Char('5')) {
            parts = true;
        } else if (isStep(line)) {
            end = true;
        } else {
            const QStringList argv = lpubArguments(line);
            if (startsWith(argv, {"INSERT", "COVER_PAGE"}) || startsWith(argv, {"INSERT", "PAGE"})) {
                page = true;
                if (i >= top)
                    (argv[1] == QLatin1String("PAGE") ? content.insertedPage : content.coverPage) = true;
            } else if (startsWith(argv, {"NOSTEP"})) {
                page = true;                // no step number
            } else if (StepNumbering::numberInLine(line) >= 0) {
                newNumber = StepNumbering::numberInLine(line);
            }
        }
        if (end) {
            if (parts && !page)
                countStep(i >= top);
            parts = page = false;
        }
    }
    if (parts && !page)         // the last step of a model does not need a STEP line
        countStep(true);
    return content;
}

QList<SubmodelUsage> SubmodelPages::allUsages(const ModelSource &source, const QStringList &models, const QString &submodel)
{
    QList<SubmodelUsage> result;
    for (const QString &model : models) {
        const QList<SubmodelUsage> list = usages(source, model, 0, source.lines(model).size());
        for (const SubmodelUsage &usage : list)
            if (usage.submodel.compare(submodel, Qt::CaseInsensitive) == 0)
                result << usage;
    }
    return result;
}

/****************************************************************************
 * Placement of submodel pages
 ***************************************************************************/

QString SubmodelPlacements::key(const QString &submodel, bool mirrored)
{
    return submodel.toLower() + (mirrored ? QLatin1String(";1") : QLatin1String(";0"));
}

void SubmodelPlacements::update(const ModelSource &source, const QString &topModel)
{
    mPlacements.clear();

    struct Usage { QString modelName; int lineNumber; QString line; };
    QHash<QString, Usage> firstUsages;
    QHash<QString, SubmodelPlacement> commands;

    // collect commands and first uses
    QSet<QString> visited;
    std::function<void(const QString &, const QString &)> collect = [&](const QString &model, const QString &colour) {
        visited.insert(model.toLower());
        const QStringList lines = source.lines(model);
        PageLineFilter filter;
        for (int i = 0; i < lines.size(); i++) {
            const QString line = lines[i].trimmed();
            if (!filter.next(line))
                continue;
            QString submodel;
            bool mirrored = false;
            if (SubmodelPages::parseCommand(line, submodel, mirrored)) {
                const QString id = key(submodel, mirrored);
                if (!commands.contains(id)) {
                    SubmodelPlacement placement;
                    placement.modelName  = model;
                    placement.lineNumber = i;
                    placement.mirrored   = mirrored;
                    commands.insert(id, placement);
                }
                continue;
            }
            QStringList part = SubmodelPages::tokens(line);
            if (part.size() != 15 || !source.isSubmodel(part[14]))
                continue;
            if (part[1] == QLatin1String("16"))
                part[1] = colour;
            const QString id = key(part[14], SubmodelPages::isMirrored(part));
            if (!firstUsages.contains(id))
                firstUsages.insert(id, { model, i, part.join(QLatin1Char(' ')) });
            if (!visited.contains(part[14].toLower()))
                collect(part[14], part[1]);
        }
    };
    collect(topModel, QLatin1String("16"));

    for (auto it = commands.begin(); it != commands.end(); ++it) {
        const auto usage = firstUsages.constFind(it.key());
        if (usage == firstUsages.constEnd())
            continue;   // not used at all or only without own pages
        SubmodelPlacement placement = it.value();
        placement.usageModelName  = usage->modelName;
        placement.usageLineNumber = usage->lineNumber;
        placement.usageLine       = usage->line;
        mPlacements.insert(it.key(), placement);
    }

    // Drop commands that are never reached, e.g. in the submodel itself, as the pages would be lost
    while (!mPlacements.isEmpty()) {
        QSet<QString> reached;
        std::function<void(const QString &, const QString &)> traverse = [&](const QString &id, const QString &model) {
            if (reached.contains(id))
                return;
            reached.insert(id);
            const QStringList lines = source.lines(model);
            PageLineFilter filter;
            for (int i = 0; i < lines.size(); i++) {
                const QString line = lines[i].trimmed();
                if (!filter.next(line))
                    continue;
                if (const SubmodelPlacement *placement = at(model, i)) {
                    const QStringList part = SubmodelPages::tokens(placement->usageLine);
                    traverse(key(part[14], placement->mirrored), part[14]);
                    continue;
                }
                const QStringList part = SubmodelPages::tokens(line);
                if (part.size() == 15 && source.isSubmodel(part[14])) {
                    const bool mirrored = SubmodelPages::isMirrored(part);
                    if (!contains(part[14], mirrored))
                        traverse(key(part[14], mirrored), part[14]);
                }
            }
        };
        traverse(key(topModel, false), topModel);

        bool changed = false;
        for (auto it = mPlacements.begin(); it != mPlacements.end();) {
            if (reached.contains(it.key())) {
                ++it;
            } else {
                it = mPlacements.erase(it);
                changed = true;
            }
        }
        if (!changed)
            break;
    }
}

const SubmodelPlacement *SubmodelPlacements::at(const QString &modelName, int lineNumber) const
{
    for (auto it = mPlacements.constBegin(); it != mPlacements.constEnd(); ++it)
        if (it->lineNumber == lineNumber && it->modelName.compare(modelName, Qt::CaseInsensitive) == 0)
            return &it.value();
    return nullptr;
}

bool SubmodelPlacements::contains(const QString &submodel, bool mirrored) const
{
    return !mPlacements.isEmpty() && mPlacements.contains(key(submodel, mirrored));
}

QList<QPair<QString, bool>> SubmodelPages::submodelsForFront(const ModelSource &source, const QString &topModel)
{
    // number of different models that use a submodel, and the order in which submodels are finished
    QHash<QString, QSet<QString>> parents;
    QHash<QString, QPair<QString, bool>> names;
    QStringList finished;
    QSet<QString> visited;

    std::function<void(const QString &)> traverse = [&](const QString &model) {
        const QStringList lines = source.lines(model);
        PageLineFilter filter;
        for (const QString &text : lines) {
            const QString line = text.trimmed();
            if (!filter.next(line))
                continue;
            const QStringList part = tokens(line);
            if (part.size() != 15 || !source.isSubmodel(part[14]))
                continue;
            const bool mirrored = isMirrored(part);
            const QString id = part[14].toLower() + (mirrored ? QLatin1String(";1") : QLatin1String(";0"));
            parents[id].insert(model.toLower());
            if (visited.contains(id))
                continue;
            visited.insert(id);
            names.insert(id, { part[14], mirrored });
            traverse(part[14]);
            finished << id;
        }
    };
    traverse(topModel);

    // the steps of some submodels are on a page of another model
    QSet<QString> joined;
    QStringList all = finished;
    all << topModel;
    for (const QString &id : all) {
        const QStringList lines = source.lines(names.contains(id) ? names[id].first : id);
        for (const JoinedSubmodel &block : joinedSubmodels(lines, 0, lines.size() - 1))
            joined.insert(block.submodel.toLower() + (block.mirrored ? QLatin1String(";1") : QLatin1String(";0")));
    }

    // submodels that are only used in one other submodel stay with it
    QList<QPair<QString, bool>> result;
    for (const QString &id : finished)
        if (!joined.contains(id) && (parents[id].size() > 1 || parents[id].contains(topModel.toLower())))
            result << names[id];
    return result;
}

/****************************************************************************
 * Pages
 ***************************************************************************/

void PageStructure::reset(const QString &topModel)
{
    mPages.clear();
    mModels.clear();
    Model model;
    model.modelName = topModel;
    mModels << model;
    mCurrent = 0;
}

void PageStructure::beginModel(const Model &model)
{
    if (mCurrent < 0)
        return;
    mModels << model;
    mModels.last().parent = mCurrent;
    mModels.last().nextTop = 0;
    int pagesBefore = 0;
    for (const Page &page : mPages)
        pagesBefore += page.model == mCurrent;
    mModels.last().afterPages = pagesBefore;
    mCurrent = mModels.size() - 1;
}

void PageStructure::endModel()
{
    if (mCurrent > 0)
        mCurrent = mModels[mCurrent].parent;
}

void PageStructure::addPage(int number, int bottomLine)
{
    if (mCurrent < 0)
        return;
    Model &model = mModels[mCurrent];
    Page page;
    page.number = number;
    page.model  = mCurrent;
    page.top    = model.nextTop;
    page.bottom = bottomLine;
    mPages << page;
    model.nextTop = bottomLine + 1;
}

bool PageStructure::operator==(const PageStructure &other) const
{
    if (mPages.size() != other.mPages.size() || mModels.size() != other.mModels.size())
        return false;
    for (int i = 0; i < mPages.size(); i++) {
        const Page &a = mPages[i], &b = other.mPages[i];
        if (a.number != b.number || a.model != b.model || a.top != b.top || a.bottom != b.bottom)
            return false;
    }
    for (int i = 0; i < mModels.size(); i++) {
        const Model &a = mModels[i], &b = other.mModels[i];
        if (a.modelName != b.modelName || a.colour != b.colour || a.mirrored != b.mirrored ||
            a.placed != b.placed || a.parent != b.parent || a.commandLine != b.commandLine ||
            a.usageModelName != b.usageModelName || a.usageLineNumber != b.usageLineNumber)
            return false;
    }
    return true;
}

/****************************************************************************
 * Edits
 ***************************************************************************/

QList<LineEdit> SubmodelPages::unplaceSubmodel(const QStringList &models, const ModelSource &source,
                                               const QString &submodel, bool mirrored)
{
    QList<LineEdit> edits;
    for (const QString &model : models) {
        const QStringList lines = source.lines(model);
        const QList<JoinedSubmodel> joined = joinedSubmodels(lines, 0, lines.size() - 1);
        const auto isJoined = [&joined](int line) {
            return std::any_of(joined.begin(), joined.end(), [line](const JoinedSubmodel &block) {
                return block.top < line && line < block.bottom; });
        };
        for (int i = lines.size() - 1; i >= 0; i--) {
            QString name;
            bool mirror = false;
            if (parseCommand(lines[i], name, mirror) && !isJoined(i) &&
                (submodel.isEmpty() || (mirror == mirrored && name.compare(submodel, Qt::CaseInsensitive) == 0)))
                edits << LineEdit{ LineEdit::Delete, model, i, QString() };
        }
    }
    return edits;
}

QList<LineEdit> SubmodelPages::placeSubmodels(const ModelSource &source, const QStringList &models,
                                              const QList<QPair<QString, bool>> &submodels,
                                              const QString &targetModel, int targetLine)
{
    // Collect the lines to delete first, every model from bottom to top
    QList<LineEdit> edits;
    for (const auto &submodel : submodels)
        edits << unplaceSubmodel(models, source, submodel.first, submodel.second);
    std::stable_sort(edits.begin(), edits.end(), [](const LineEdit &a, const LineEdit &b) {
        return a.modelName != b.modelName ? a.modelName < b.modelName : a.lineNumber > b.lineNumber;
    });

    int line = targetLine;
    for (const LineEdit &edit : edits)
        if (edit.lineNumber < targetLine && edit.modelName.compare(targetModel, Qt::CaseInsensitive) == 0)
            line--;

    for (const auto &submodel : submodels)
        edits << LineEdit{ LineEdit::Insert, targetModel, line++, command(submodel.first, submodel.second) };
    return edits;
}

namespace {

/* the rotation that a step gets from its ROTSTEP line or a preceding one */
QStringList stepRotations(const QStringList &lines, int end)
{
    QStringList result;
    QString rotation;
    for (int i = 0; i < end; i++) {
        if (!SubmodelPages::isStep(lines[i]))
            continue;
        if (matches(lines[i], "^\\s*0\\s+ROTSTEP\\s+END\\b"))
            rotation.clear();
        else if (matches(lines[i], "^\\s*0\\s+ROTSTEP\\b"))
            rotation = lines[i].trimmed();
        result << rotation;
    }
    return result;
}

int stepCount(const QStringList &lines, int first, int last)
{
    int count = 0;
    for (int i = first; i < last; i++)
        count += SubmodelPages::isStep(lines[i]);
    return count;
}

/* the edits that turn the lines before into the lines after, outside of the common start and end */
QList<LineEdit> difference(const QString &modelName, const QStringList &before, const QStringList &after)
{
    QList<LineEdit> edits;
    int start = 0;
    while (start < before.size() && start < after.size() && before[start] == after[start])
        start++;
    int endBefore = before.size(), endAfter = after.size();
    while (endBefore > start && endAfter > start && before[endBefore - 1] == after[endAfter - 1]) {
        endBefore--;
        endAfter--;
    }
    for (int i = endBefore - 1; i >= start; i--)
        edits << LineEdit{ LineEdit::Delete, modelName, i, QString() };
    for (int i = start; i < endAfter; i++)
        edits << LineEdit{ LineEdit::Insert, modelName, i, after[i] };
    return edits;
}

bool isMultiStep(const QString &line, const char *what)
{
    return startsWith(lpubArguments(line), {"MULTI_STEP", what});
}

/* false if the steps depend on each other so that pages cannot be moved or deleted */
bool canRearrange(const QStringList &lines, int end, QString &error)
{
    for (int i = 0; i < end; i++) {
        if (matches(lines[i], "^\\s*0\\s+BUFEXCHG\\b") ||
            startsWith(lpubArguments(lines[i]), {"BUILD_MOD"})) {
            error = trText("Pages of a model with buffer exchange or build modification commands cannot be moved or deleted.");
            return false;
        }
        if (matches(lines[i], "^\\s*0\\s+ROTSTEP\\b.*\\bADD\\b")) {
            error = trText("Pages of a model with additive ROTSTEP commands cannot be moved or deleted.");
            return false;
        }
    }
    return true;
}

/* give every step the wanted rotation */
void restoreRotations(QStringList &lines, int end, const QStringList &rotations)
{
    QString active;
    int step = 0;
    for (int i = 0; i < end; i++) {
        if (!SubmodelPages::isStep(lines[i]))
            continue;
        const QString wanted = rotations.value(step++);
        const bool plain = matches(lines[i], "^\\s*0\\s+STEP\\b");
        if (plain ? active != wanted : true) {
            const QString line = wanted.isEmpty()
                    ? QLatin1String(active.isEmpty() ? "0 STEP" : "0 ROTSTEP END") : wanted;
            // keep the text of lines that already have the right effect
            const bool ends = matches(lines[i], "^\\s*0\\s+ROTSTEP\\s+END\\b");
            if (!(ends && wanted.isEmpty()) && lines[i].trimmed() != line)
                lines[i] = line;
        }
        active = wanted;
    }
}

/* a setting that also applies to the following pages */
bool isLastingSetting(const QString &line)
{
    const QStringList argv = lpubArguments(line);
    if (argv.isEmpty() || argv.contains(QLatin1String("LOCAL")) ||
        argv.contains(QLatin1String("BEGIN")) || argv.contains(QLatin1String("END")))
        return false;
    return argv.contains(QLatin1String("GLOBAL")) || argv[0] == QLatin1String("SUBMODEL_PAGES") ||
           matches(argv[0], "^(ASSEM|PLI|PAGE|STEP_NUMBER|RESOLUTION|CALLOUT|MULTI_STEP)$");
}

} // namespace

QList<LineEdit> SubmodelPages::movePages(const ModelSource &source, const QString &modelName,
                                         int top, int bottom, int target, QString &error)
{
    const QStringList before = source.lines(modelName);
    QStringList lines = before;
    int end = endOfContent(lines);
    error.clear();

    if (target >= top && target <= bottom + 1)
        return QList<LineEdit>();   // already there

    if (!canRearrange(lines, end, error))
        return QList<LineEdit>();

    // every page must end with a step
    int last = end - 1;
    while (last >= 0 && isMultiStep(lines[last], "END"))
        last--;
    if (last >= 0 && !isStep(lines[last])) {
        lines.insert(last + 1, QLatin1String("0 STEP"));
        end++;
        if (bottom >= last)
            bottom++;
        if (target > last)
            target++;
    }
    bottom = qMin(bottom, end - 1);
    target = qMin(target, end);

    // move the lines and the rotations of their steps
    QStringList rotations = stepRotations(lines, end);
    const int firstStep  = stepCount(lines, 0, top);
    const int count      = stepCount(lines, top, bottom + 1);
    int targetStep       = stepCount(lines, 0, target);
    const QStringList block = lines.mid(top, bottom - top + 1);
    const QStringList blockRotations = rotations.mid(firstStep, count);

    for (int i = 0; i < block.size(); i++)
        lines.removeAt(top);
    for (int i = 0; i < count; i++)
        rotations.removeAt(firstStep);
    if (target > top) {
        target -= block.size();
        targetStep -= count;
    }
    for (int i = 0; i < block.size(); i++)
        lines.insert(target + i, block[i]);
    for (int i = 0; i < count; i++)
        rotations.insert(targetStep + i, blockRotations[i]);

    restoreRotations(lines, end, rotations);
    return difference(modelName, before, lines);
}

QList<LineEdit> SubmodelPages::deletePages(const ModelSource &source, const QString &modelName,
                                           int top, int bottom, QString &error)
{
    const QStringList before = source.lines(modelName);
    QStringList lines = before;
    int end = endOfContent(lines);
    error.clear();
    top = qMax(top, firstContentLine(source, modelName));
    bottom = qMin(bottom, end - 1);
    if (top > bottom || !canRearrange(lines, end, error))
        return QList<LineEdit>();

    QStringList rotations = stepRotations(lines, end);
    const int firstStep = stepCount(lines, 0, top);
    for (int i = stepCount(lines, top, bottom + 1); i > 0; i--)
        rotations.removeAt(firstStep);

    // settings are only needed if there is a page after them
    QStringList kept;
    bool callout = false, multiStep = false;
    for (int i = top; i <= bottom && bottom + 1 < end; i++) {
        const QStringList argv = lpubArguments(lines[i]);
        if (startsWith(argv, {"CALLOUT", "BEGIN"}))
            callout = true;
        else if (startsWith(argv, {"CALLOUT", "END"}))
            callout = false;
        else if (isMultiStep(lines[i], "BEGIN"))
            multiStep = true;
        else if (isMultiStep(lines[i], "END"))
            multiStep = false;
        const bool block = callout || (multiStep && startsWith(argv, {"MULTI_STEP"}));
        if (isLastingSetting(lines[i]) && (!block || argv.contains(QLatin1String("GLOBAL"))))
            kept << lines[i];
    }

    lines = lines.mid(0, top) + kept + lines.mid(bottom + 1);
    end += kept.size() - (bottom - top + 1);
    restoreRotations(lines, end, rotations);
    return difference(modelName, before, lines);
}

QList<LineEdit> SubmodelPages::ignoreSubmodel(const ModelSource &source, const QStringList &models,
                                              const QString &submodel, bool mirrored)
{
    QList<LineEdit> edits;
    for (const QString &model : models) {
        const QStringList before = source.lines(model);
        QStringList lines = before;
        QList<int> uses;
        PageLineFilter filter;
        for (int i = 0; i < before.size(); i++) {
            const QString line = before[i].trimmed();
            if (!filter.next(line) || !line.startsWith(QLatin1Char('1')))
                continue;
            const QStringList part = tokens(line);
            if (part.size() == 15 && part.last().compare(submodel, Qt::CaseInsensitive) == 0 && isMirrored(part) == mirrored)
                uses << i;
        }

        QSet<int> obsolete;             // outlines and insets of the submodel
        for (const SubmodelUsage &usage : usages(source, model, 0, before.size()))
            if (usage.calloutTop >= 0 && uses.contains(usage.firstLine))
                for (int i = usage.calloutTop; i <= usage.calloutBottom; i++)
                    if (startsWith(lpubArguments(before[i]), {"CALLOUT"}))
                        obsolete << i;

        for (int i = before.size() - 1; i >= 0; i--) {
            if (uses.contains(i)) {
                lines.insert(i + 1, QLatin1String("0 !LPUB PART END"));
                lines.insert(i, QLatin1String("0 !LPUB PART BEGIN IGN"));
            } else if (obsolete.contains(i)) {
                lines.removeAt(i);
            }
        }
        // the pages are not placed any more
        for (int i = lines.size() - 1; i >= 0; i--) {
            QString name;
            bool mirror = false;
            if (parseCommand(lines[i], name, mirror) && mirror == mirrored && name.compare(submodel, Qt::CaseInsensitive) == 0)
                lines.removeAt(i);
        }
        edits << difference(model, before, lines);
    }
    return edits;
}

QList<LineEdit> SubmodelPages::mergePages(const ModelSource &source, const QString &modelName,
                                          int top, int bottom, QString &error)
{
    const QStringList before = source.lines(modelName);
    const int end = endOfContent(before);
    error.clear();
    bottom = qMin(bottom, end - 1);

    QStringList commands, steps;
    bool callout = false;
    for (int i = top; i <= bottom; i++) {
        const QStringList argv = lpubArguments(before[i]);
        if (startsWith(argv, {"CALLOUT", "BEGIN"}) || startsWith(argv, {"CALLOUT", "END"}))
            callout = argv[1] == QLatin1String("BEGIN");
        if (startsWith(argv, {"INSERT"}) && argv.size() > 1 &&
            (argv[1] == QLatin1String("PAGE")  || argv[1] == QLatin1String("COVER_PAGE") ||
             argv[1] == QLatin1String("MODEL") || argv[1] == QLatin1String("DISPLAY_MODEL"))) {
            error = trText("Cover pages, inserted pages and display model pages cannot be merged.");
            return QList<LineEdit>();
        }
        if (startsWith(argv, {"SUBMODEL_PAGES"}) && !callout)
            commands << before[i];      // the submodels are built before the merged page
        else if (!isMultiStep(before[i], "BEGIN") && !isMultiStep(before[i], "END"))
            steps << before[i];
    }
    while (!steps.isEmpty() && steps.last().trimmed().isEmpty())
        steps.removeLast();
    if (steps.isEmpty())
        return QList<LineEdit>();
    if (!isStep(steps.last()))
        steps << QLatin1String("0 STEP");

    QStringList after = before.mid(0, top);
    after << commands << QLatin1String("0 !LPUB MULTI_STEP BEGIN") << steps << QLatin1String("0 !LPUB MULTI_STEP END");
    after << before.mid(bottom + 1);
    return difference(modelName, before, after);
}

namespace {

/* the callout of a line, to skip the callouts within a model */
class CalloutFilter
{
public:
    bool inside(const QString &line)
    {
        const QStringList argv = lpubArguments(line);
        if (startsWith(argv, {"CALLOUT", "BEGIN"}))
            return mInside = true;
        const bool result = mInside;
        if (startsWith(argv, {"CALLOUT", "END"}))
            mInside = false;
        return result;
    }
private:
    bool mInside = false;
};

bool isPartLine(const QString &line)
{
    const QString text = line.trimmed();
    return text.size() > 1 && text[0] >= QLatin1Char('1') && text[0] <= QLatin1Char('5') && text[1].isSpace();
}

/* the text after the last word of a setting, e.g. of ASSEM MODEL_SCALE, without LOCAL and GLOBAL */
QString settingValue(const QString &line, int words)
{
    QStringList argv = lpubArguments(line).mid(words);
    argv.removeAll(QLatin1String("LOCAL"));
    argv.removeAll(QLatin1String("GLOBAL"));
    return argv.join(QLatin1Char(' '));
}

/* value of [MULTI_STEP] ASSEM name at the first step in the lines top..bottom, empty if it was never set */
QString assemblySetting(const QStringList &lines, int top, int bottom, bool group, const char *name)
{
    QString lasting, local;
    CalloutFilter callouts;
    for (int i = 0; i <= bottom && i < lines.size(); i++) {
        if (callouts.inside(lines[i]))
            continue;
        if (i >= top && SubmodelPages::isStep(lines[i]))
            break;
        QStringList argv = lpubArguments(lines[i]);
        if (group != startsWith(argv, {"MULTI_STEP"}))
            continue;
        if (group)
            argv.removeFirst();
        if (!startsWith(argv, {"ASSEM", name}))
            continue;
        const QString value = settingValue(lines[i], group ? 3 : 2);
        if (!argv.contains(QLatin1String("LOCAL")))
            lasting = value;
        else if (i >= top)
            local = value;
    }
    return local.isEmpty() ? lasting : local;
}

/* the command with another group of settings, e.g. CALLOUT instead of MULTI_STEP. Empty: without */
QString withGroup(const QString &line, const QString &oldGroup, const QString &newGroup)
{
    QString result = line;
    const QRegularExpression rx(QString("^(\\s*0\\s+!?LPUB\\s+)%1").arg(oldGroup.isEmpty() ? QString() : oldGroup + "\\s+"));
    result.replace(rx, newGroup.isEmpty() ? QString("\\1") : QString("\\1%1 ").arg(newGroup));
    return result;
}

const int StepsPerRow = 6;

/* the steps of a model for a callout */
QStringList stepsForCallout(const QStringList &lines)
{
    QStringList result;
    CalloutFilter callouts;
    bool divider = false;
    for (const QString &line : lines) {
        const QStringList argv = lpubArguments(line);
        if (callouts.inside(line) || argv.isEmpty() || argv.contains(QLatin1String("GLOBAL"))) {
            result << line;
        } else if (startsWith(argv, {"MULTI_STEP"})) {
            const QString what = argv.value(1);
            if (startsWith(argv, {"MULTI_STEP", "ASSEM", "MODEL_SCALE"}))
                continue;
            divider |= what == QLatin1String("DIVIDER");
            if (what == QLatin1String("ASSEM") || what.startsWith(QLatin1String("DIVIDER")) ||
                what == QLatin1String("STEP_NUMBER") || what == QLatin1String("SEPARATOR"))
                result << withGroup(line, "MULTI_STEP", "CALLOUT");
        } else if (startsWith(argv, {"ASSEM", "MODEL_SCALE"}) || startsWith(argv, {"CALLOUT", "ASSEM", "MODEL_SCALE"})) {
            continue;                       // all steps on the page have the same scale
        } else if (startsWith(argv, {"ASSEM"}) && argv.value(1) != QLatin1String("PLACEMENT")) {
            result << withGroup(line, QString(), "CALLOUT");
        } else {
            divider |= startsWith(argv, {"CALLOUT", "DIVIDER"});
            result << line;
        }
    }

    // rows of steps
    QList<int> ends;
    bool parts = false;
    for (int i = 0; i < result.size(); i++) {
        parts |= isPartLine(result[i]);
        if (parts && SubmodelPages::isStep(result[i])) {
            ends << i;
            parts = false;
        }
    }
    const int steps = ends.size() + parts;
    if (!divider && steps > StepsPerRow) {
        const int rows = (steps + StepsPerRow - 1) / StepsPerRow;
        const int perRow = (steps + rows - 1) / rows;
        for (int i = ((steps - 1) / perRow) * perRow; i > 0; i -= perRow)
            result.insert(ends[i - 1] + 1, QLatin1String("0 !LPUB CALLOUT DIVIDER"));
    }
    return result;
}

} // namespace

QList<JoinedSubmodel> SubmodelPages::joinedSubmodels(const QStringList &lines, int first, int last)
{
    QList<JoinedSubmodel> result;
    JoinedSubmodel current;
    for (int i = qMax(0, first); i <= last && i < lines.size(); i++) {
        const QStringList argv = lpubArguments(lines[i]);
        if (startsWith(argv, {"CALLOUT", "BEGIN"})) {
            current = JoinedSubmodel();
            current.top = argv.size() == 2 ? i : -1;
        } else if (startsWith(argv, {"CALLOUT", "END"})) {
            current.bottom = i;
            if (current.top >= 0 && !current.submodel.isEmpty())
                result << current;
            current = JoinedSubmodel();
        } else if (current.top >= 0) {
            parseCommand(lines[i], current.submodel, current.mirrored);
        }
    }
    return result;
}

bool SubmodelPages::containsSubmodel(const ModelSource &source, const QString &modelName, const QString &submodel)
{
    QSet<QString> visited;
    std::function<bool(const QString &)> contains = [&](const QString &model) {
        visited.insert(model.toLower());
        const QStringList lines = source.lines(model);
        for (const QString &line : lines) {
            const QStringList part = line.trimmed().startsWith(QLatin1Char('1')) ? tokens(line) : QStringList();
            if (part.size() != 15 || !source.isSubmodel(part[14]))
                continue;
            if (part[14].compare(submodel, Qt::CaseInsensitive) == 0 ||
                (!visited.contains(part[14].toLower()) && contains(part[14])))
                return true;
        }
        return false;
    };
    return contains(modelName);
}

QList<LineEdit> SubmodelPages::joinSubmodels(const ModelSource &source, const QStringList &models, const QString &modelName,
                                             int top, int bottom, const QList<QPair<QString, bool>> &submodels, QString &error)
{
    error.clear();
    top = qMax(top, firstContentLine(source, modelName));

    // one step group for the page, this also refuses cover pages and the like
    QStringList lines = source.lines(modelName);
    bottom = qMin(bottom, endOfContent(lines) - 1);
    bool group = false;
    for (int i = top; i <= bottom; i++)
        group |= isMultiStep(lines[i], "BEGIN");
    const QString scale  = assemblySetting(lines, top, bottom, group, "MODEL_SCALE");
    const QString angles = assemblySetting(lines, top, bottom, group, "CAMERA_ANGLES");
    const QList<LineEdit> merge = mergePages(source, modelName, top, bottom, error);
    if (!error.isEmpty() || submodels.isEmpty())
        return QList<LineEdit>();
    if (!group) {
        const int size = lines.size();
        apply(merge, modelName, lines);
        bottom += lines.size() - size;
    }
    int begin = top;
    while (begin <= bottom && !isMultiStep(lines[begin], "BEGIN"))
        begin++;
    if (!group) {
        QStringList settings;
        if (!scale.isEmpty())
            settings << QString("0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL %1").arg(scale);
        if (!angles.isEmpty())
            settings << QString("0 !LPUB MULTI_STEP ASSEM CAMERA_ANGLES LOCAL %1").arg(angles);
        for (const QString &line : settings) {
            lines.insert(begin + 1, line);
            bottom++;
        }
    }

    // the callouts belong to the last step with parts
    CalloutFilter callouts;
    int step = -1;
    bool parts = false;
    for (int i = begin; i <= bottom; i++) {
        parts |= !callouts.inside(lines[i]) && isPartLine(lines[i]);
        if (parts && isStep(lines[i])) {
            step = i;
            parts = false;
        }
    }
    if (step < 0) {
        error = trText("The steps of a submodel can only be added to a page with steps.");
        return QList<LineEdit>();
    }
    static const char *places[] = { "BOTTOM CENTER", "TOP CENTER", "RIGHT CENTER", "LEFT CENTER" };
    int count = joinedSubmodels(lines, begin, bottom).size();
    QStringList blocks;
    for (const auto &submodel : submodels) {
        blocks << "0 !LPUB CALLOUT BEGIN" << "0 !LPUB CALLOUT ALLOC LOCAL HORIZONTAL"
               << QString("0 !LPUB CALLOUT ASSEM MODEL_SCALE %1").arg(scale.isEmpty() ? QString("1.0000") : scale)
               << QString("0 !LPUB CALLOUT PLACEMENT LOCAL %1 MULTI_STEP OUTSIDE").arg(places[count++ % 4])
               << command(submodel.first, submodel.second) << "0 !LPUB CALLOUT END";
    }
    for (int i = 0; i < blocks.size(); i++)
        lines.insert(step + i, blocks[i]);
    const int blocksTop = step, blocksBottom = step + int(blocks.size()) - 1;

    // submodels that are only used in the joined submodels are built before this page
    QStringList before;
    for (const auto &submodel : submodels) {
        const QStringList content = source.lines(submodel.first);
        for (const SubmodelUsage &usage : usages(source, submodel.first, 0, content.size())) {
            if (usage.use == SubmodelUseSteps || usage.submodel.compare(modelName, Qt::CaseInsensitive) == 0)
                continue;
            bool other = false;
            for (const QString &model : models) {
                const QStringList text = source.lines(model);
                for (const QString &line : text) {
                    QString name;
                    bool mirrored = false;
                    other |= parseCommand(line, name, mirrored) && mirrored == usage.mirrored &&
                             name.compare(usage.submodel, Qt::CaseInsensitive) == 0;
                }
                if (model.compare(submodel.first, Qt::CaseInsensitive) == 0)
                    continue;
                for (const SubmodelUsage &use : usages(source, model, 0, text.size()))
                    other |= use.use != SubmodelUseSteps && use.mirrored == usage.mirrored &&
                             use.submodel.compare(usage.submodel, Qt::CaseInsensitive) == 0;
            }
            const QString line = command(usage.submodel, usage.mirrored);
            if (!other && !before.contains(line))
                before << line;
        }
    }

    QList<LineEdit> edits;
    for (const QString &model : models) {
        const bool host = model.compare(modelName, Qt::CaseInsensitive) == 0;
        const QStringList old = source.lines(model);
        QStringList text = host ? lines : old;
        // the submodels may have had other positions
        for (int i = text.size() - 1; i >= 0; i--) {
            QString name;
            bool mirrored = false;
            if ((host && i >= blocksTop && i <= blocksBottom) || !parseCommand(text[i], name, mirrored))
                continue;
            for (const auto &submodel : submodels) {
                if (submodel.second == mirrored && name.compare(submodel.first, Qt::CaseInsensitive) == 0) {
                    text.removeAt(i);
                    begin -= host && i < begin;
                    break;
                }
            }
        }
        if (host) {
            for (int i = 0; i < before.size(); i++)
                text.insert(begin + i, before[i]);
        } else {
            for (const auto &submodel : submodels) {
                if (model.compare(submodel.first, Qt::CaseInsensitive) == 0) {
                    text = stepsForCallout(text);
                    break;
                }
            }
        }
        edits << difference(model, old, text);
    }
    return edits;
}

QList<LineEdit> SubmodelPages::separateSubmodels(const ModelSource &source, const QString &modelName, int top, int bottom)
{
    const QStringList before = source.lines(modelName);
    const QList<JoinedSubmodel> joined = joinedSubmodels(before, top, bottom);
    QList<LineEdit> edits;
    QSet<QString> done;
    for (const JoinedSubmodel &block : joined) {
        if (done.contains(block.submodel.toLower()))
            continue;
        done.insert(block.submodel.toLower());
        QString scale;
        for (int i = block.top; i <= block.bottom; i++)
            if (startsWith(lpubArguments(before[i]), {"CALLOUT", "ASSEM", "MODEL_SCALE"}))
                scale = settingValue(before[i], 3);

        const QStringList old = source.lines(block.submodel);
        const int first = firstContentLine(source, block.submodel);
        int end = endOfContent(old);
        QStringList text = old;
        if (end > first && !isStep(text[end - 1]))
            text.insert(end++, QLatin1String("0 STEP"));
        int steps = 0;
        bool parts = false;
        for (int i = first; i < end; i++) {
            parts |= isPartLine(text[i]);
            if (parts && isStep(text[i])) {
                steps++;
                parts = false;
            }
        }
        const QString group = steps > 1 ? QString("MULTI_STEP") : QString();
        QStringList result = text.mid(0, first);
        if (steps > 1)
            result << "0 !LPUB MULTI_STEP BEGIN" << "0 !LPUB MULTI_STEP ALLOC HORIZONTAL";
        CalloutFilter callouts;
        bool begin = true;
        for (int i = first; i < end; i++) {
            const QStringList argv = lpubArguments(text[i]);
            const bool divider = startsWith(argv, {"CALLOUT"}) && argv.value(1).startsWith(QLatin1String("DIVIDER"));
            if (begin && !divider && !scale.isEmpty()) {
                result << withGroup("0 !LPUB ASSEM MODEL_SCALE LOCAL " + scale, QString(), group);
                begin = false;
            }
            const bool own = !callouts.inside(text[i]) && startsWith(argv, {"CALLOUT"}) && !argv.contains(QLatin1String("GLOBAL"));
            if (!own)
                result << text[i];
            else if (steps > 1 || !divider)
                result << withGroup(text[i], "CALLOUT", group);
            begin |= isStep(text[i]) && i + 1 < end;
        }
        if (steps > 1)
            result << "0 !LPUB MULTI_STEP END";
        edits << difference(block.submodel, old, result + text.mid(end));
    }

    // the callouts, and the step group if it was only made for them
    QStringList lines = before;
    bottom = qMin(bottom, int(lines.size()) - 1);
    for (int k = joined.size() - 1; k >= 0; k--) {
        for (int i = joined[k].bottom; i >= joined[k].top; i--) {
            lines.removeAt(i);
            bottom--;
        }
    }
    if (!joined.isEmpty() && pageContent(source, modelName, top, bottom).steps == 1)
        for (int i = bottom; i >= top; i--)
            if (isMultiStep(lines[i], "BEGIN") || isMultiStep(lines[i], "END") || isMultiStep(lines[i], "ASSEM"))
                lines.removeAt(i);
    return edits + difference(modelName, before, lines);
}

QList<LineEdit> SubmodelPages::splitPage(const ModelSource &source, const QString &modelName,
                                         int top, int bottom, QString &error)
{
    const QStringList lines = source.lines(modelName);
    error.clear();
    QList<LineEdit> edits;
    for (int i = qMin(bottom, int(lines.size()) - 1); i >= top; i--)
        if (startsWith(lpubArguments(lines[i]), {"MULTI_STEP"}) &&
            (isMultiStep(lines[i], "BEGIN") || isMultiStep(lines[i], "END") || isMultiStep(lines[i], "DIVIDER") ||
             isMultiStep(lines[i], "DIVIDER_POINTER") || isMultiStep(lines[i], "DIVIDER_POINTER_ATTRIBUTE")))
            edits << LineEdit{ LineEdit::Delete, modelName, i, QString() };
    if (edits.isEmpty())
        error = trText("This page has only one step.");
    return edits;
}

bool SubmodelPages::isPageHidden(const QStringList &lines, int top, int bottom)
{
    for (int i = qMax(0, top); i <= bottom && i < lines.size(); i++)
        if (startsWith(lpubArguments(lines[i]), {"HIDE_PAGE"}))
            return true;
    return false;
}

QList<LineEdit> SubmodelPages::hidePage(const ModelSource &source, const QString &modelName, int top, int bottom, bool hide)
{
    const QStringList lines = source.lines(modelName);
    QList<LineEdit> edits;
    if (hide == isPageHidden(lines, top, bottom))
        return edits;
    if (hide) {
        edits << LineEdit{ LineEdit::Insert, modelName, qMin(bottom, qMax(top, firstContentLine(source, modelName))),
                           "0 !LPUB HIDE_PAGE" };
        return edits;
    }
    for (int i = qMin(bottom, int(lines.size()) - 1); i >= qMax(0, top); i--)
        if (startsWith(lpubArguments(lines[i]), {"HIDE_PAGE"}))
            edits << LineEdit{ LineEdit::Delete, modelName, i, QString() };
    return edits;
}

void SubmodelPages::apply(const QList<LineEdit> &edits, const QString &modelName, QStringList &lines)
{
    for (const LineEdit &edit : edits) {
        if (edit.modelName.compare(modelName, Qt::CaseInsensitive) != 0)
            continue;
        switch (edit.type) {
        case LineEdit::Insert:  lines.insert(edit.lineNumber, edit.line);  break;
        case LineEdit::Replace: lines[edit.lineNumber] = edit.line;        break;
        case LineEdit::Delete:  lines.removeAt(edit.lineNumber);           break;
        }
    }
}
