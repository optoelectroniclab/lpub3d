/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "maincolor.h"

#include <QAction>
#include <QMenu>
#include <QRegularExpression>

#include "lc_global.h"
#include "lc_colors.h"

#include "ldrawcolordialog.h"
#include "lpub.h"
#include "submodelpages.h"

namespace
{

QAction *setAction    = nullptr;
QAction *removeAction = nullptr;

const QRegularExpression &setting()
{
    static const QRegularExpression expression("^\\s*0\\s+!?LPUB\\s+MAIN_COLOR\\s+(?:GLOBAL\\s+)?\"?(\\d+)\"?\\s*$");
    return expression;
}

bool isKnown(int colorCode)
{
    return colorCode != LDRAW_MATERIAL_COLOUR && lcGetColorCode(lcGetColorIndex(quint32(colorCode))) == colorCode;
}

void setCode(int colorCode)
{
    const QString modelName = lpub->ldrawFile.topLevelFile();
    if (modelName.isEmpty())
        return;
    gui->beginMacro("MainColor");
    const QStringList lines = lpub->ldrawFile.contents(modelName);
    for (int i = int(lines.size()) - 1; i >= 0; i--)
        if (lines[i].contains(setting()))
            gui->deleteLine(Where(modelName, i));
    if (colorCode != LDRAW_MATERIAL_COLOUR)
        gui->insertLine(Where(modelName, SubmodelPages::firstContentLine(LDrawModelSource(&lpub->ldrawFile), modelName)),
                        QString("0 !LPUB MAIN_COLOR GLOBAL %1").arg(colorCode));
    gui->endMacro();
}

void choose()
{
    const int current = MainColor::code().toInt();
    int index = -1;
    LDrawColorDialog::getLDrawColor(current, index, gui);
    if (index < 0)
        return;
    const int chosen = lcGetColorCode(index);
    if (chosen != current)
        setCode(chosen);
}

void updateActions()
{
    const bool file = !lpub->ldrawFile.topLevelFile().isEmpty();
    const int current = MainColor::code().toInt();
    setAction->setText(current == LDRAW_MATERIAL_COLOUR ? QObject::tr("Main Color...")
                                                        : QObject::tr("Main Color (%1)...").arg(gColorList[lcGetColorIndex(quint32(current))].Name));
    setAction->setEnabled(file);
    removeAction->setVisible(current != LDRAW_MATERIAL_COLOUR);
}

} // namespace

QString MainColor::code()
{
    const QStringList lines = lpub->ldrawFile.contents(lpub->ldrawFile.topLevelFile());
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1String("1 ")))
            break;
        const QRegularExpressionMatch match = setting().match(line);
        if (match.hasMatch() && isKnown(match.captured(1).toInt()))
            return QString::number(match.captured(1).toInt());
    }
    return QString(LDRAW_MAIN_MATERIAL_COLOUR);
}

QString MainColor::addLine()
{
    const QString color = code();
    return color == QLatin1String(LDRAW_MAIN_MATERIAL_COLOUR)
               ? QString() : QString("1 %1 0 0 0 1 0 0 0 1 0 0 0 1 %2").arg(color, lpub->ldrawFile.topLevelFile());
}

QString MainColor::codeOf(const QString &addLine)
{
    const QStringList tokens = SubmodelPages::tokens(addLine);
    return tokens.size() > 14 && tokens[0] == QLatin1String("1") ? tokens[1] : QString(LDRAW_MAIN_MATERIAL_COLOUR);
}

QStringList MainColor::colored(const QStringList &lines, const QString &colorCode)
{
    static const QRegularExpression mainColor("^\\s*[134]\\s+(16)\\s");
    QStringList result = lines;
    if (colorCode != QLatin1String(LDRAW_MAIN_MATERIAL_COLOUR))
        for (QString &line : result)
            if (const QRegularExpressionMatch match = mainColor.match(line); match.hasMatch())
                line.replace(match.capturedStart(1), 2, colorCode);
    return result;
}

void MainColor::createActions()
{
    if (setAction)
        return;
    setAction = new QAction(QIcon(":/resources/submodelcolor.png"), QObject::tr("Main Color..."), gui);
    setAction->setObjectName("mainColorAct.1");
    setAction->setStatusTip(QObject::tr("Set the color of the parts of this file that have the main color (16)"));
    setAction->setEnabled(false);
    removeAction = new QAction(QObject::tr("Remove Main Color"), gui);
    removeAction->setObjectName("removeMainColorAct.1");
    removeAction->setStatusTip(QObject::tr("Show the parts that have the main color (16) in the default color again"));
    removeAction->setVisible(false);
    // the pages are updated, so the menu has to be closed before
    QObject::connect(setAction, &QAction::triggered, gui, [] () { choose(); }, Qt::QueuedConnection);
    QObject::connect(removeAction, &QAction::triggered, gui, [] () { setCode(LDRAW_MATERIAL_COLOUR); }, Qt::QueuedConnection);
}

void MainColor::addToMenu(QMenu *menu)
{
    createActions();
    updateActions();
    menu->addAction(setAction);
    menu->addAction(removeAction);
    QObject::connect(menu, &QMenu::aboutToShow, setAction, [] () { updateActions(); });
}
