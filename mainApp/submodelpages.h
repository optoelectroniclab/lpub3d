/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

/****************************************************************************
 *
 * Page structure of a model file.
 *
 * By default the pages of a submodel are inserted before the page of the step
 * that uses it. The command
 *
 *   0 !LPUB SUBMODEL_PAGES [MIRRORED] "submodel.ldr"
 *
 * places them where the command is instead, e.g. at the front of the main
 * model. The submodel is then not repeated where it is used.
 *
 * This file only works on the text lines of the models (see ModelSource). It
 * finds valid placements and calculates the edits needed to move or merge
 * pages. It neither uses the GUI nor changes the model by itself.
 *
 ***************************************************************************/

#ifndef SUBMODELPAGES_H
#define SUBMODELPAGES_H

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

/* Access to the lines of the models */

class ModelSource
{
public:
    virtual ~ModelSource() {}
    virtual QStringList lines(const QString &modelName) const = 0;
    virtual bool isSubmodel(const QString &modelName) const = 0;
};

/* How the use of a submodel is shown in the step that uses it */

enum SubmodelUse {
    SubmodelUsePlain,    // no special marking
    SubmodelUseOutline,  // CALLOUT BEGIN HIGHLIGHT
    SubmodelUseInset,    // CALLOUT BEGIN ASSEMBLED | ROTATED
    SubmodelUseSteps     // CALLOUT BEGIN
};

/* Adjacent uses of the same submodel in one step */

struct SubmodelUsage
{
    QString     modelName;             // the model that uses the submodel
    QString     submodel;
    bool        mirrored    = false;
    SubmodelUse use         = SubmodelUsePlain;
    int         firstLine   = -1;      // first and last line that add the submodel
    int         lastLine    = -1;
    int         count       = 0;
    int         calloutTop  = -1;      // CALLOUT BEGIN and END lines, -1 if there are none
    int         calloutBottom = -1;
};

/* Explicit placement of the pages of a submodel */

struct SubmodelPlacement
{
    QString modelName;                 // position of the command
    int     lineNumber = -1;
    QString usageModelName;            // first use of the submodel
    int     usageLineNumber = -1;
    QString usageLine;                 // part line of the first use, colour 16 is resolved
    bool    mirrored = false;
};

class SubmodelPlacements
{
public:
    /* find the valid SUBMODEL_PAGES commands */
    void update(const ModelSource &source, const QString &topModel);

    /* placement for the command at the given position, nullptr if it has no effect */
    const SubmodelPlacement *at(const QString &modelName, int lineNumber) const;

    /* true if the pages of the submodel are placed with a command */
    bool contains(const QString &submodel, bool mirrored) const;

    bool isEmpty() const { return mPlacements.isEmpty(); }

private:
    static QString key(const QString &submodel, bool mirrored);

    QHash<QString, SubmodelPlacement> mPlacements;
};

/* The steps of a submodel on a page of a model that does not use it there, see joinedpages.h */

struct JoinedSubmodel
{
    int     top    = -1;               // CALLOUT BEGIN and END
    int     bottom = -1;
    QString submodel;
    bool    mirrored = false;
};

/* The pages of the instructions in reading order. The records are made while the pages are counted. */

class PageStructure
{
public:
    struct Page
    {
        int     number;
        int     model;          // index in models()
        int     top;            // lines of the page in its model, including both
        int     bottom;
    };

    struct Model
    {
        QString modelName;
        QString colour;
        bool    mirrored = false;
        bool    placed   = false;       // the pages are placed with a command
        int     parent   = -1;          // the pages of the submodel are between those of this model
        int     nextTop  = 0;           // first line of the next page
        int     afterPages = 0;         // number of pages of the parent before the submodel
        int     commandLine = -1;       // line in the parent that adds the pages
        QString usageModelName;         // where the submodel is used first
        int     usageLineNumber = -1;
    };

    void reset(const QString &topModel);
    void beginModel(const Model &model);
    void endModel();
    void addPage(int number, int bottomLine);

    const QList<Model> &models() const { return mModels; }
    const QList<Page>  &pages()  const { return mPages; }

    bool operator==(const PageStructure &other) const;

private:
    int          mCurrent = -1;
    QList<Model> mModels;
    QList<Page>  mPages;
};

/* A change of the lines of one model */

struct LineEdit
{
    enum Type { Insert, Replace, Delete } type;
    QString modelName;
    int     lineNumber;
    QString line;
};

namespace SubmodelPages
{
    /* tokens of an LDraw line, the last token of a part line is the file name */
    QStringList tokens(const QString &line);

    bool isMirrored(const QStringList &partTokens);

    /* true for a SUBMODEL_PAGES command */
    bool parseCommand(const QString &line, QString &submodel, bool &mirrored);

    QString command(const QString &submodel, bool mirrored);

    bool isStep(const QString &line);          // STEP or ROTSTEP

    /* uses of submodels in the lines first..last (last is excluded) */
    QList<SubmodelUsage> usages(const ModelSource &source, const QString &modelName, int first, int last);

    /* uses of a submodel in all models */
    QList<SubmodelUsage> allUsages(const ModelSource &source, const QStringList &models, const QString &submodel);

    /* submodels whose steps are shown in the lines first..last (last is included) without using them */
    QList<JoinedSubmodel> joinedSubmodels(const QStringList &lines, int first, int last);

    /* true if the model contains the submodel, also within other submodels */
    bool containsSubmodel(const ModelSource &source, const QString &modelName, const QString &submodel);

    /* What is on a page, the steps have the numbers of the model */
    struct PageContent
    {
        int  steps        = 0;
        int  firstStep    = 1;
        int  lastStep     = 1;
        bool coverPage    = false;
        bool insertedPage = false;
    };
    PageContent pageContent(const ModelSource &source, const QString &modelName, int top, int bottom);

    /* first line after the header and the global settings of a model */
    int firstContentLine(const ModelSource &source, const QString &modelName);

    /* line after the content of a model, before a trailing NOFILE and blank lines */
    int endOfContent(const QStringList &lines);

    /* Submodels to place at the front so that everything is assembled before it is used in
     * the top model. A submodel precedes the submodels that use it. */
    QList<QPair<QString, bool>> submodelsForFront(const ModelSource &source, const QString &topModel);

    /*
     * The functions below return the edits in the order in which they must be applied. The line
     * numbers already include the effect of the preceding edits. If the change is not possible
     * the result is empty and error tells why.
     */

    /* Place the pages of the submodels before the given line. Existing commands are removed. */
    QList<LineEdit> placeSubmodels(const ModelSource &source, const QStringList &models,
                                   const QList<QPair<QString, bool>> &submodels,
                                   const QString &targetModel, int targetLine);

    /* Remove the commands for a submodel (all if the name is empty) */
    QList<LineEdit> unplaceSubmodel(const QStringList &models, const ModelSource &source,
                                    const QString &submodel, bool mirrored);

    /* Move the lines top..bottom (bottom included) of whole pages before the target line.
     * The rotation of every step (ROTSTEP) is kept. */
    QList<LineEdit> movePages(const ModelSource &source, const QString &modelName,
                              int top, int bottom, int target, QString &error);

    /* Delete the lines top..bottom (bottom included) of whole pages with their parts. The rotation of the
     * other steps and the settings that also apply to the following pages are kept. */
    QList<LineEdit> deletePages(const ModelSource &source, const QString &modelName,
                                int top, int bottom, QString &error);

    /* A page is hidden in exports with a HIDE_PAGE command in its lines, bottom is included */
    bool isPageHidden(const QStringList &lines, int top, int bottom);
    QList<LineEdit> hidePage(const ModelSource &source, const QString &modelName, int top, int bottom, bool hide);

    /* Ignore a submodel wherever it would get pages: it stays in the model but has no building steps */
    QList<LineEdit> ignoreSubmodel(const ModelSource &source, const QStringList &models,
                                   const QString &submodel, bool mirrored);

    /* Put the steps of consecutive pages, lines top..bottom, on one page */
    QList<LineEdit> mergePages(const ModelSource &source, const QString &modelName,
                               int top, int bottom, QString &error);

    /* Show all steps of the submodels (name, mirrored) on the page with the lines top..bottom */
    QList<LineEdit> joinSubmodels(const ModelSource &source, const QStringList &models, const QString &modelName,
                                  int top, int bottom, const QList<QPair<QString, bool>> &submodels, QString &error);

    /* Give the joined submodels in the lines top..bottom pages of their own again */
    QList<LineEdit> separateSubmodels(const ModelSource &source, const QString &modelName, int top, int bottom);

    /* Give every step of a page its own page */
    QList<LineEdit> splitPage(const ModelSource &source, const QString &modelName,
                              int top, int bottom, QString &error);

    /* apply edits to lines - for tests */
    void apply(const QList<LineEdit> &edits, const QString &modelName, QStringList &lines);
}

#endif // SUBMODELPAGES_H
