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
 * Arrangement of the parts of a bill of materials or parts list.
 *
 * All arrangements that placePli creates for the possible heights of the table
 * are calculated once, in the sort order and also with the wide parts first, so
 * that they share columns and do not make the columns of small parts wide. The
 * setting of the user then selects one of them.
 *
 ***************************************************************************/

#include "pli.h"

#include <algorithm>

namespace
{

const int MaxHeight      = 10000000;
const int MaxWideLimits  = 9;

/* keep the sort order, but put the parts that are wider than the limit first. 0 is no limit. */
QList<QString> wideFirst(const QList<QString> &keys, const QHash<QString, PliPart *> &parts, int limit)
{
    if (!limit)
        return keys;
    QList<QString> wide, narrow;
    for (const QString &key : keys)
        (parts[key]->width > limit ? wide : narrow) << key;
    return wide + narrow;
}

/* limits that are worth a try: up to MaxWideLimits widths, from the median to the second widest part */
QList<int> wideLimits(const QHash<QString, PliPart *> &parts)
{
    QList<int> widths;
    for (const PliPart *part : parts)
        widths << part->width;
    std::sort(widths.begin(), widths.end());
    widths = widths.mid(widths.size() / 2);
    widths.erase(std::unique(widths.begin(), widths.end()), widths.end());
    if (!widths.isEmpty())
        widths.removeLast();

    QList<int> limits;
    limits << 0;
    const int count = qMin(int(widths.size()), MaxWideLimits);
    for (int i = 0; i < count; i++)
        limits << widths[i * widths.size() / count];
    return limits;
}

} // namespace

const QVector<PliLayout> &Pli::findLayouts()
{
    if (!layouts.isEmpty())
        return layouts;

    const QList<int> limits = bom ? wideLimits(parts) : QList<int>() << 0;
    const int maxPageHeight = 2 * pageSizeP(meta, 1);
    for (int limit : limits) {
        QList<QString> keys = wideFirst(sortedKeys, parts, limit);
        int height = MaxHeight;
        while (true) {
            PliLayout layout;
            layout.wideLimit = limit;
            if (placePli(keys, MaxHeight, height, pliMeta.pack.value(), pliMeta.sort.value(),
                         layout.columns, layout.width, layout.height) != 0)
                break;
            // Every height down to the one that is used gives the same arrangement. For the table,
            // which can have many parts, small differences are skipped, mostly of the high ones
            layout.constraint = columnHeight;
            layouts << layout;
            if (columnHeight <= tallestPart)
                break;
            height = columnHeight - 1;
            if (bom)
                height = qMin(height, int(height * (height > maxPageHeight ? 0.97 : 0.995)));
        }
    }
    return layouts;
}

PliLayout Pli::selectLayout(const ConstrainData &constrain)
{
    const QVector<PliLayout> &all = findLayouts();
    if (all.isEmpty())
        return PliLayout();

    // the lowest score wins, what does not match the setting comes after all that do
    const double noMatch = 1.0e12;
    // not up to the edge of the page
    auto available = [this] (int axis) {
        const double length = pageSizeP(meta, axis);
        return qMax(1.0, length - 2.0 * qMax(double(pliMeta.margin.valuePixels(axis)), 0.02 * length));
    };
    const double pageWidth  = available(XX);
    const double pageHeight = available(YY);
    auto score = [&] (const PliLayout &layout) {
        const double width = layout.width, height = layout.height, area = width * height;
        // the bigger one of the parts of the page width and height that are used
        const double usedPage = qMax(width / pageWidth, height / pageHeight);
        switch (constrain.type) {
        case ConstrainData::PliConstrainHeight:
            return layout.constraint <= constrain.constraint.height ? width : noMatch + height;
        case ConstrainData::PliConstrainWidth:
            return width <= constrain.constraint.width ? height : noMatch + width;
        case ConstrainData::PliConstrainColumns:
            return qAbs(layout.columns - constrain.constraint.columns) * noMatch + (bom ? usedPage : layout.constraint);
        case ConstrainData::PliConstrainSquare:
            return usedPage <= 1.0 ? qMax(width, height) : noMatch * usedPage;
        default:
            return usedPage <= 1.0 ? area : noMatch * usedPage;
        }
    };

    PliLayout best = all.first();
    double bestScore = score(best);
    for (const PliLayout &layout : all) {
        const double newScore = score(layout);
        if (newScore < bestScore) {
            best = layout;
            bestScore = newScore;
        }
    }
    return best;
}

void Pli::placeLayout(PliLayout &layout)
{
    QList<QString> keys = wideFirst(sortedKeys, parts, layout.wideLimit);
    placePli(keys, MaxHeight, layout.constraint, pliMeta.pack.value(), pliMeta.sort.value(),
             layout.columns, layout.width, layout.height);
}

QMap<int, int> Pli::columnWidths()
{
    // the parts keep the arrangement that is shown
    struct Position { int left, bot, col; };
    QHash<PliPart *, Position> shown;
    for (PliPart *part : parts)
        shown[part] = { part->left, part->bot, part->col };

    QMap<int, int> widths;
    for (const PliLayout &layout : findLayouts())
        widths[layout.columns] = 0;
    ConstrainData constrain;
    constrain.type = ConstrainData::PliConstrainColumns;
    const QList<int> columns = widths.keys();
    for (int count : columns) {
        constrain.constraint.columns = count;
        widths[count] = selectLayout(constrain).width;
    }

    // all parts beside each other
    if (parts.size() > widths.lastKey()) {
        const int width = size[XX], height = size[YY];
        placeCols(sortedKeys);
        widths[parts.size()] = size[XX];
        size[XX] = width;
        size[YY] = height;
    }

    for (auto part = shown.constBegin(); part != shown.constEnd(); ++part) {
        part.key()->left = part->left;
        part.key()->bot  = part->bot;
        part.key()->col  = part->col;
    }
    return widths;
}

QSizeF Pli::fixedSize() const
{
    // widest picture of each column, and height of the pictures of each column
    QMap<int, int> pictureWidth, pictureHeight;
    for (const PliPart *part : parts) {
        pictureWidth[part->col] = qMax(pictureWidth[part->col], part->width > part->pixmapWidth ? 0 : part->pixmapWidth);
        pictureHeight[part->col] += part->pixmapHeight;
    }
    int width = 0, height = 0;
    for (int value : pictureWidth)
        width += value;
    for (int value : pictureHeight)
        height = qMax(height, value);
    return QSizeF(qMax(0, size[XX] - width), qMax(0, size[YY] - height));
}
