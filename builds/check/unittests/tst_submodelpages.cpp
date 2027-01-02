#include <QtTest>

#include "imageoutline.h"
#include "pageshapes.h"
#include "submodelpages.h"

namespace {

const char Part[] = "1 4 0 0 0 1 0 0 0 1 0 0 0 1 3001.dat";

QString use(const QString &name, bool mirrored = false, const QString &colour = "16")
{
    return QString("1 %1 0 0 0 %2 0 0 0 1 0 0 0 1 %3").arg(colour, mirrored ? "-1" : "1", name);
}

class Models : public ModelSource
{
public:
    QMap<QString, QStringList> content;
    QStringList lines(const QString &name) const override { return content.value(name.toLower()); }
    bool isSubmodel(const QString &name) const override { return content.contains(name.toLower()); }

    QStringList applied(const QList<LineEdit> &edits, const QString &name) const
    {
        QStringList result = lines(name);
        SubmodelPages::apply(edits, name, result);
        return result;
    }
};

} // namespace

class TestSubmodelPages : public QObject
{
    Q_OBJECT

private slots:
    void command();
    void mirrored();
    void usages();
    void contentOfPages();
    void placements();
    void unreachablePlacements();
    void front();
    void placeAndRemove();
    void move();
    void moveKeepsRotation();
    void moveLastPageWithoutStep();
    void deletePages();
    void ignore();
    void join();
    void pageShapes();
    void joinSingleStep();
    void merge();
    void hidePage();
    void mergeRefusesCoverPage();
    void split();
    void outline();
};

void TestSubmodelPages::command()
{
    QString name;
    bool mirrored = true;
    QVERIFY(SubmodelPages::parseCommand(SubmodelPages::command("left wing.ldr", false), name, mirrored));
    QCOMPARE(name, QString("left wing.ldr"));
    QVERIFY(!mirrored);
    QVERIFY(SubmodelPages::parseCommand(SubmodelPages::command("a.ldr", true), name, mirrored));
    QCOMPARE(name, QString("a.ldr"));
    QVERIFY(mirrored);
    QVERIFY(!SubmodelPages::parseCommand("0 // SUBMODEL_PAGES", name, mirrored));
}

void TestSubmodelPages::mirrored()
{
    QVERIFY(!SubmodelPages::isMirrored(SubmodelPages::tokens(use("a.ldr"))));
    QVERIFY(SubmodelPages::isMirrored(SubmodelPages::tokens(use("a.ldr", true))));
    QCOMPARE(SubmodelPages::tokens(use("my part.ldr")).last(), QString("my part.ldr"));
}

void TestSubmodelPages::usages()
{
    Models m;
    m.content["a.ldr"] = QStringList{ Part };
    m.content["b.ldr"] = QStringList{ Part };
    m.content["main.ldr"] = QStringList{
        use("a.ldr"), use("a.ldr"), use("b.ldr"), "0 STEP",
        "0 !LPUB CALLOUT BEGIN HIGHLIGHT", use("a.ldr"), "0 !LPUB CALLOUT END",
        "0 !LPUB CALLOUT BEGIN ROTATED", use("a.ldr", true), "0 !LPUB CALLOUT END",
        "0 !LPUB CALLOUT BEGIN", use("b.ldr"), "0 !LPUB CALLOUT END", "0 STEP" };
    const QList<SubmodelUsage> list = SubmodelPages::usages(m, "main.ldr", 0, 100);
    QCOMPARE(list.size(), 5);
    QCOMPARE(list[0].count, 2);
    QCOMPARE(list[0].use, SubmodelUsePlain);
    QCOMPARE(list[1].submodel, QString("b.ldr"));
    QCOMPARE(list[2].use, SubmodelUseOutline);
    QCOMPARE(list[2].calloutTop, 4);
    QCOMPARE(list[2].calloutBottom, 6);
    QCOMPARE(list[3].use, SubmodelUseInset);
    QVERIFY(list[3].mirrored);
    QCOMPARE(list[4].use, SubmodelUseSteps);
    QCOMPARE(SubmodelPages::allUsages(m, { "a.ldr", "b.ldr", "main.ldr" }, "A.LDR").size(), 3);
}

void TestSubmodelPages::contentOfPages()
{
    Models m;
    m.content["main.ldr"] = QStringList{ "0 !LPUB INSERT COVER_PAGE FRONT", "0 STEP", Part, "0 STEP", Part, "0 STEP", Part, "" };
    SubmodelPages::PageContent c = SubmodelPages::pageContent(m, "main.ldr", 0, 1);
    QVERIFY(c.coverPage);
    c = SubmodelPages::pageContent(m, "main.ldr", 2, 5);
    QCOMPARE(c.firstStep, 1);
    QCOMPARE(c.steps, 2);
    c = SubmodelPages::pageContent(m, "main.ldr", 6, 7);
    QCOMPARE(c.firstStep, 3);
    QCOMPARE(c.steps, 1);
}

void TestSubmodelPages::placements()
{
    Models m;
    m.content["a.ldr"] = QStringList{ Part };
    m.content["main.ldr"] = QStringList{
        SubmodelPages::command("a.ldr", false), Part, "0 STEP", SubmodelPages::command("a.ldr", false),
        use("a.ldr", false, "4"), "0 STEP" };
    SubmodelPlacements p;
    p.update(m, "main.ldr");
    QVERIFY(p.contains("A.ldr", false));
    QVERIFY(!p.contains("a.ldr", true));
    QVERIFY(p.at("main.ldr", 0));
    QCOMPARE(p.at("main.ldr", 0)->usageLineNumber, 4);
    QVERIFY(!p.at("main.ldr", 3));      // only the first command counts
}

void TestSubmodelPages::unreachablePlacements()
{
    Models m;
    m.content["a.ldr"] = QStringList{ SubmodelPages::command("a.ldr", false), Part };
    m.content["b.ldr"] = QStringList{ Part };
    m.content["main.ldr"] = QStringList{
        use("a.ldr"), SubmodelPages::command("b.ldr", false),
        "0 !LPUB CALLOUT BEGIN", use("b.ldr"), "0 !LPUB CALLOUT END", "0 STEP" };
    SubmodelPlacements p;
    p.update(m, "main.ldr");
    QVERIFY(p.isEmpty());       // within itself, and without own pages
}

void TestSubmodelPages::front()
{
    Models m;
    m.content["wheel.ldr"] = QStringList{ Part };
    m.content["bolt.ldr"]  = QStringList{ Part };
    m.content["axle.ldr"]  = QStringList{ use("bolt.ldr"), use("wheel.ldr") };
    m.content["main.ldr"]  = QStringList{ use("axle.ldr"), "0 STEP", use("wheel.ldr"), "0 STEP" };
    const QList<QPair<QString, bool>> expected{ { "wheel.ldr", false }, { "axle.ldr", false } };
    QCOMPARE(SubmodelPages::submodelsForFront(m, "main.ldr"), expected);    // bolts stay with the axle
}

void TestSubmodelPages::placeAndRemove()
{
    Models m;
    const QStringList original{ "0 main", Part, "0 STEP", use("a.ldr"), use("b.ldr"), "0 STEP" };
    m.content["a.ldr"] = m.content["b.ldr"] = QStringList{ Part };
    m.content["main.ldr"] = original;
    const QStringList models{ "main.ldr", "a.ldr", "b.ldr" };

    m.content["main.ldr"] = m.applied(SubmodelPages::placeSubmodels(m, models, { { "a.ldr", false }, { "b.ldr", false } },
                                                                    "main.ldr", 1), "main.ldr");
    QCOMPARE(m.content["main.ldr"].mid(1, 2),
             QStringList({ "0 !LPUB SUBMODEL_PAGES \"a.ldr\"", "0 !LPUB SUBMODEL_PAGES \"b.ldr\"" }));

    // placing again moves the commands
    m.content["main.ldr"] = m.applied(SubmodelPages::placeSubmodels(m, models, { { "a.ldr", false } }, "main.ldr", 5), "main.ldr");
    QCOMPARE(m.content["main.ldr"], QStringList({ "0 main", "0 !LPUB SUBMODEL_PAGES \"b.ldr\"", Part, "0 STEP",
                                                  "0 !LPUB SUBMODEL_PAGES \"a.ldr\"", use("a.ldr"), use("b.ldr"), "0 STEP" }));

    m.content["main.ldr"] = m.applied(SubmodelPages::unplaceSubmodel(models, m, QString(), false), "main.ldr");
    QCOMPARE(m.content["main.ldr"], original);
}

void TestSubmodelPages::move()
{
    Models m;
    m.content["main.ldr"] = QStringList{ "0 main", "1 1", "0 STEP", "1 2", "0 STEP", "1 3", "0 STEP" };
    QString error;
    QCOMPARE(m.applied(SubmodelPages::movePages(m, "main.ldr", 5, 6, 1, error), "main.ldr"),
             QStringList({ "0 main", "1 3", "0 STEP", "1 1", "0 STEP", "1 2", "0 STEP" }));
    QCOMPARE(m.applied(SubmodelPages::movePages(m, "main.ldr", 1, 2, 7, error), "main.ldr"),
             QStringList({ "0 main", "1 2", "0 STEP", "1 3", "0 STEP", "1 1", "0 STEP" }));
    QVERIFY(SubmodelPages::movePages(m, "main.ldr", 3, 4, 3, error).isEmpty());
    QVERIFY(SubmodelPages::movePages(m, "main.ldr", 3, 4, 5, error).isEmpty());
    QVERIFY(error.isEmpty());
}

void TestSubmodelPages::moveKeepsRotation()
{
    // step 2 and 3 are rotated
    Models m;
    m.content["main.ldr"] = QStringList{ "1 1", "0 STEP", "1 2", "0 ROTSTEP 0 90 0 REL", "1 3", "0 STEP", "1 4", "0 ROTSTEP END" };
    QString error;
    QCOMPARE(m.applied(SubmodelPages::movePages(m, "main.ldr", 4, 5, 0, error), "main.ldr"),
             QStringList({ "1 3", "0 ROTSTEP 0 90 0 REL", "1 1", "0 ROTSTEP END", "1 2", "0 ROTSTEP 0 90 0 REL", "1 4", "0 ROTSTEP END" }));
}

void TestSubmodelPages::moveLastPageWithoutStep()
{
    Models m;
    m.content["main.ldr"] = QStringList{ "1 1", "0 STEP", "1 2", "", "0 NOFILE" };
    QString error;
    QCOMPARE(m.applied(SubmodelPages::movePages(m, "main.ldr", 2, 4, 0, error), "main.ldr"),
             QStringList({ "1 2", "0 STEP", "1 1", "0 STEP", "", "0 NOFILE" }));
}

void TestSubmodelPages::deletePages()
{
    Models m;
    QString error;
    m.content["main.ldr"] = QStringList{ "0 main", "0 !LPUB PAGE SIZE GLOBAL 1 1", "1 1", "0 STEP",
                                         "0 !LPUB ASSEM MODEL_SCALE 0.5", "0 !LPUB PLI SHOW LOCAL FALSE", "1 2", "0 ROTSTEP 1 2 3 ABS",
                                         "1 3", "0 STEP", "1 4", "0 ROTSTEP END", "0 NOFILE" };
    // the scale and the rotation of the third step are kept
    QCOMPARE(m.applied(SubmodelPages::deletePages(m, "main.ldr", 4, 7, error), "main.ldr"),
             QStringList({ "0 main", "0 !LPUB PAGE SIZE GLOBAL 1 1", "1 1", "0 STEP", "0 !LPUB ASSEM MODEL_SCALE 0.5",
                           "1 3", "0 ROTSTEP 1 2 3 ABS", "1 4", "0 ROTSTEP END", "0 NOFILE" }));
    // the first page keeps the header
    QCOMPARE(m.applied(SubmodelPages::deletePages(m, "main.ldr", 0, 3, error), "main.ldr").mid(0, 3),
             QStringList({ "0 main", "0 !LPUB PAGE SIZE GLOBAL 1 1", "0 !LPUB ASSEM MODEL_SCALE 0.5" }));
    // the last page
    QCOMPARE(m.applied(SubmodelPages::deletePages(m, "main.ldr", 10, 12, error), "main.ldr").mid(8),
             QStringList({ "1 3", "0 STEP", "0 NOFILE" }));
    QVERIFY(error.isEmpty());
    m.content["main.ldr"] = QStringList{ "0 main", "1 1", "0 BUFEXCHG A STORE", "0 STEP", "1 2", "0 STEP" };
    QVERIFY(SubmodelPages::deletePages(m, "main.ldr", 4, 5, error).isEmpty());
    QVERIFY(!error.isEmpty());
}

void TestSubmodelPages::ignore()
{
    Models m;
    m.content["a.ldr"] = QStringList{ Part };
    m.content["main.ldr"] = QStringList{ "0 main", "0 !LPUB SUBMODEL_PAGES \"a.ldr\"", Part, "0 STEP", use("a.ldr"), "0 STEP",
                                         "0 !LPUB CALLOUT BEGIN", use("a.ldr"), "0 !LPUB CALLOUT END", "0 STEP",
                                         "0 !LPUB CALLOUT BEGIN HIGHLIGHT", use("a.ldr"), "0 !LPUB CALLOUT END", "0 STEP" };
    m.content["main.ldr"] = m.applied(SubmodelPages::ignoreSubmodel(m, { "main.ldr", "a.ldr" }, "A.LDR", false), "main.ldr");
    const QStringList expected{ "0 main", Part, "0 STEP", "0 !LPUB PART BEGIN IGN", use("a.ldr"), "0 !LPUB PART END", "0 STEP",
                                "0 !LPUB CALLOUT BEGIN", use("a.ldr"), "0 !LPUB CALLOUT END", "0 STEP",
                                "0 !LPUB PART BEGIN IGN", use("a.ldr"), "0 !LPUB PART END", "0 STEP" };
    QCOMPARE(m.content["main.ldr"], expected);
    // nothing to do
    QVERIFY(SubmodelPages::ignoreSubmodel(m, { "main.ldr", "a.ldr" }, "a.ldr", false).isEmpty());
}

void TestSubmodelPages::pageShapes()
{
    PageShape shape;
    const QString arrow = "ARROW 0.1000 0.2000 0.5000 0.2000 SIZE 0.3000 LINE \"#ff0000\" 0.0200 FILL \"#80ffffff\" BEHIND";
    QVERIFY(PageShape::read(QString(arrow).split(' '), shape));
    QCOMPARE(shape.text(), arrow);
    QVERIFY(shape.behind && shape.isFilled() && shape.line == QColor(Qt::red) && shape.fill.alpha() == 128);
    // from x 100 to 500, the head is 30 wide
    QCOMPARE(shape.path(QSizeF(1000, 500), 100).boundingRect(), QRectF(100, 85, 400, 30));
    QCOMPARE(shape.headCorner(QSizeF(1000, 500), 100), QPointF(470, 115));

    QVERIFY(PageShape::read({ "RECTANGLE", "0.5", "0.6", "0.1", "0.2" }, shape));
    QVERIFY(!shape.isFilled() && !shape.behind);
    QCOMPARE(shape.path(QSizeF(100, 100), 100).boundingRect(), QRectF(10, 20, 40, 40));
    QVERIFY(shape.text().endsWith("FILL \"none\""));

    QVERIFY(!PageShape::read({ "CIRCLE", "0", "0", "1", "1" }, shape));
    QVERIFY(!PageShape::read({ "ARROW", "0", "0", "1" }, shape));
    QVERIFY(!PageShape::read({ "ARROW", "0", "0", "1", "x" }, shape));
    QVERIFY(!PageShape::read({ "ARROW", "0", "0", "1", "1", "LINE", "nocolor", "1" }, shape));
}

void TestSubmodelPages::join()
{
    Models m;
    m.content["car.ldr"] = QStringList{ "0 car", "0 !LPUB MULTI_STEP BEGIN", "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 1.2",
                                        Part, "0 STEP", Part, "0 STEP", "0 !LPUB MULTI_STEP END" };
    const QStringList trailer{ "0 trailer", "0 !LPUB MULTI_STEP BEGIN", "0 !LPUB MULTI_STEP ALLOC HORIZONTAL",
                               "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 0.5", "0 !LPUB MULTI_STEP ASSEM CAMERA_ANGLES LOCAL 23 45",
                               Part, "0 STEP", "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 0.5", use("wheel.ldr"), "0 STEP",
                               "0 !LPUB MULTI_STEP END" };
    m.content["trailer.ldr"] = trailer;
    m.content["wheel.ldr"] = QStringList{ Part, "0 STEP" };
    m.content["main.ldr"] = QStringList{ "0 main", "0 !LPUB SUBMODEL_PAGES \"trailer.ldr\"", Part, "0 STEP",
                                         use("car.ldr"), use("trailer.ldr"), "0 STEP" };
    const QStringList models{ "main.ldr", "car.ldr", "trailer.ldr", "wheel.ldr" };
    QString error;
    const QList<LineEdit> edits = SubmodelPages::joinSubmodels(m, models, "car.ldr", 0, 7, { { "trailer.ldr", false } }, error);
    QVERIFY(error.isEmpty());
    for (const QString &model : models)
        m.content[model] = m.applied(edits, model);
    QCOMPARE(m.content["car.ldr"],
             QStringList({ "0 car", "0 !LPUB SUBMODEL_PAGES \"wheel.ldr\"", "0 !LPUB MULTI_STEP BEGIN",
                           "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 1.2", Part, "0 STEP", Part,
                           "0 !LPUB CALLOUT BEGIN", "0 !LPUB CALLOUT ALLOC LOCAL HORIZONTAL",
                           "0 !LPUB CALLOUT ASSEM MODEL_SCALE 1.2",
                           "0 !LPUB CALLOUT PLACEMENT LOCAL BOTTOM CENTER MULTI_STEP OUTSIDE",
                           "0 !LPUB SUBMODEL_PAGES \"trailer.ldr\"", "0 !LPUB CALLOUT END", "0 STEP", "0 !LPUB MULTI_STEP END" }));
    QCOMPARE(m.content["trailer.ldr"],
             QStringList({ "0 trailer", "0 !LPUB CALLOUT ASSEM CAMERA_ANGLES LOCAL 23 45", Part, "0 STEP", use("wheel.ldr"), "0 STEP" }));
    QCOMPARE(m.content["main.ldr"].mid(0, 2), QStringList({ "0 main", Part }));

    SubmodelPlacements placements;
    placements.update(m, "main.ldr");
    QVERIFY(placements.contains("trailer.ldr", false));
    QVERIFY(placements.contains("wheel.ldr", false));
    QVERIFY(placements.at("car.ldr", 11));

    // the default order and the submodels at the front do not change it
    QCOMPARE(SubmodelPages::unplaceSubmodel(models, m, QString(), false).size(), 1);
    for (const auto &submodel : SubmodelPages::submodelsForFront(m, "main.ldr"))
        QVERIFY(submodel.first != "trailer.ldr");

    const QList<LineEdit> back = SubmodelPages::separateSubmodels(m, "car.ldr", 2, 14);
    QCOMPARE(SubmodelPages::joinedSubmodels(m.applied(back, "car.ldr"), 0, 100).size(), 0);
    QCOMPARE(m.applied(back, "car.ldr").size(), 9);
    QCOMPARE(m.applied(back, "trailer.ldr"),
             QStringList({ "0 trailer", "0 !LPUB MULTI_STEP BEGIN", "0 !LPUB MULTI_STEP ALLOC HORIZONTAL",
                           "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 1.2", "0 !LPUB MULTI_STEP ASSEM CAMERA_ANGLES LOCAL 23 45",
                           Part, "0 STEP", "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 1.2", use("wheel.ldr"), "0 STEP",
                           "0 !LPUB MULTI_STEP END" }));
}

void TestSubmodelPages::joinSingleStep()
{
    Models m;
    const QStringList car{ "0 car", "0 !LPUB ASSEM MODEL_SCALE 0.4", Part, "0 STEP", "0 !LPUB ASSEM CAMERA_ANGLES LOCAL 1 2", Part, "0 STEP" };
    m.content["car.ldr"] = car;
    m.content["a.ldr"] = QStringList{ "0 a" };
    for (int i = 0; i < 8; i++)
        m.content["a.ldr"] << Part << "0 STEP";
    m.content["main.ldr"] = QStringList{ "0 main", use("car.ldr"), use("a.ldr"), "0 STEP" };
    const QStringList models{ "main.ldr", "car.ldr", "a.ldr" };
    QString error;
    const QList<LineEdit> edits = SubmodelPages::joinSubmodels(m, models, "car.ldr", 4, 6, { { "a.ldr", false } }, error);
    QVERIFY(error.isEmpty());
    for (const QString &model : models)
        m.content[model] = m.applied(edits, model);
    QCOMPARE(m.content["car.ldr"].mid(4, 5),
             QStringList({ "0 !LPUB MULTI_STEP BEGIN", "0 !LPUB MULTI_STEP ASSEM CAMERA_ANGLES LOCAL 1 2",
                           "0 !LPUB MULTI_STEP ASSEM MODEL_SCALE LOCAL 0.4", "0 !LPUB ASSEM CAMERA_ANGLES LOCAL 1 2", Part }));
    // two rows of steps
    QCOMPARE(m.content["a.ldr"].indexOf("0 !LPUB CALLOUT DIVIDER"), 9);
    QCOMPARE(m.content["a.ldr"].count("0 !LPUB CALLOUT DIVIDER"), 1);
    QCOMPARE(m.applied(SubmodelPages::separateSubmodels(m, "car.ldr", 4, m.content["car.ldr"].size() - 1), "car.ldr"), car);

    m.content["main.ldr"] = QStringList{ "0 main", "0 !LPUB INSERT PAGE", "0 STEP", use("car.ldr"), use("a.ldr"), "0 STEP" };
    QVERIFY(SubmodelPages::joinSubmodels(m, models, "main.ldr", 1, 2, { { "a.ldr", false } }, error).isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(SubmodelPages::containsSubmodel(m, "main.ldr", "A.LDR"));
    QVERIFY(!SubmodelPages::containsSubmodel(m, "a.ldr", "car.ldr"));
}

void TestSubmodelPages::merge()
{
    Models m;
    const QStringList original{ "0 main", "1 1", "0 STEP", "0 !LPUB SUBMODEL_PAGES \"a.ldr\"", "1 2", "0 STEP", "1 3" };
    m.content["main.ldr"] = original;
    QString error;
    m.content["main.ldr"] = m.applied(SubmodelPages::mergePages(m, "main.ldr", 1, 5, error), "main.ldr");
    QCOMPARE(m.content["main.ldr"], QStringList({ "0 main", "0 !LPUB SUBMODEL_PAGES \"a.ldr\"", "0 !LPUB MULTI_STEP BEGIN",
                                                  "1 1", "0 STEP", "1 2", "0 STEP", "0 !LPUB MULTI_STEP END", "1 3" }));
    // merge a merged page with another one
    m.content["main.ldr"] = m.applied(SubmodelPages::mergePages(m, "main.ldr", 1, 8, error), "main.ldr");
    QCOMPARE(m.content["main.ldr"].filter("MULTI_STEP").size(), 2);
    QCOMPARE(m.content["main.ldr"].last(), QString("0 !LPUB MULTI_STEP END"));
}

void TestSubmodelPages::hidePage()
{
    Models m;
    const QStringList original{ "0 main", "0 Name: main.ldr", "0 !LPUB PAGE SIZE GLOBAL 8 11", "1 1", "0 STEP",
                                "1 2", "0 STEP", "1 3" };
    m.content["main.ldr"] = original;
    const auto hide = [&m](int top, int bottom, bool on) {
        m.content["main.ldr"] = m.applied(SubmodelPages::hidePage(m, "main.ldr", top, bottom, on), "main.ldr");
    };
    // after the header of the model
    hide(0, 4, true);
    QCOMPARE(m.content["main.ldr"][3], QString("0 !LPUB HIDE_PAGE"));
    QCOMPARE(m.content["main.ldr"].size(), original.size() + 1);
    QVERIFY(SubmodelPages::isPageHidden(m.content["main.ldr"], 0, 5));
    QVERIFY(!SubmodelPages::isPageHidden(m.content["main.ldr"], 6, 7));
    hide(0, 5, true);                   // is hidden already
    QCOMPARE(m.content["main.ldr"].size(), original.size() + 1);
    hide(0, 5, false);
    QCOMPARE(m.content["main.ldr"], original);
    // the last page has no STEP and only one line
    hide(7, 7, true);
    QCOMPARE(m.content["main.ldr"].mid(6), QStringList({ "0 STEP", "0 !LPUB HIDE_PAGE", "1 3" }));
    hide(7, 8, false);
    QCOMPARE(m.content["main.ldr"], original);
}

void TestSubmodelPages::mergeRefusesCoverPage()
{
    Models m;
    m.content["main.ldr"] = QStringList{ "0 !LPUB INSERT COVER_PAGE FRONT", "0 STEP", "1 2", "0 STEP" };
    QString error;
    QVERIFY(SubmodelPages::mergePages(m, "main.ldr", 0, 3, error).isEmpty());
    QVERIFY(!error.isEmpty());
}

void TestSubmodelPages::split()
{
    Models m;
    m.content["main.ldr"] = QStringList{ "0 !LPUB MULTI_STEP BEGIN", "1 1", "0 STEP", "0 !LPUB MULTI_STEP DIVIDER", "1 2",
                                         "0 STEP", "0 !LPUB MULTI_STEP END" };
    QString error;
    QCOMPARE(m.applied(SubmodelPages::splitPage(m, "main.ldr", 0, 6, error), "main.ldr"),
             QStringList({ "1 1", "0 STEP", "1 2", "0 STEP" }));
}

void TestSubmodelPages::outline()
{
    // two parts with a small gap get one line around them
    QImage render(200, 100, QImage::Format_ARGB32);
    render.fill(Qt::transparent);
    QImage mask(200, 100, QImage::Format_Grayscale8);
    mask.fill(0);
    for (int y = 30; y < 70; y++)
        for (int x = 50; x < 150; x++)
            if (x != 100)
                mask.scanLine(y)[x] = 255;
    QPoint offset;
    const QImage line = ImageOutline::outline(mask, Qt::red, 6, offset);
    QVERIFY(!line.isNull());
    const auto alpha = [&](int x, int y) { return qAlpha(line.pixel(QPoint(x, y) - offset)); };
    QCOMPARE(alpha(75, 50), 0);         // the parts stay visible
    QCOMPARE(alpha(100, 50), 0);        // no line in the gap
    QVERIFY(alpha(75, 27) > 200);       // line above and beside the parts
    QVERIFY(alpha(47, 50) > 200);
    QCOMPARE(alpha(20, 50), 0);
}

QTEST_GUILESS_MAIN(TestSubmodelPages)
#include "tst_submodelpages.moc"
