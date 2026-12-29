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
 * are calculated once, in the sort order and also with the wide parts of a colour
 * together, so that they share columns and do not make the columns of small parts
 * wide. The setting of the user then selects one of them.
 *
 ***************************************************************************/

#include "pli.h"

#include <algorithm>

namespace
{

const int MaxHeight      = 10000000;
const int MaxWideLimits  = 9;

/* where the wide parts of a colour are placed */
enum WideOrder
{
    WideFirst,
    AlternateWideFirst, // the next colour begins with the kind of parts with which the last one ended
    AlternateWideLast,
    NumWideOrders
};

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

/* Parts of different groups are not mixed: these are the colours if the table is sorted by colour first */
QString Pli::sortGroup(const PliPart *part)
{
    if (!bom)
        return QString();
    switch (tokenMap[pliMeta.sortOrder.primary.value()]) {
    case PartColour:
        return part->sortColour;
    case PartCategory:
        return part->sortCategory;
    default:
        return QString();
    }
}

/* the parts in the sort order, but within each group the wide and the narrow parts together */
QList<QString> Pli::layoutKeys(const PliLayout &layout)
{
    if (!layout.wideLimit)
        return sortedKeys;
    QList<QString> keys;
    bool wideFirst = layout.wideOrder != AlternateWideLast;
    for (int i = 0; i < sortedKeys.size();) {
        const QString group = sortGroup(parts[sortedKeys[i]]);
        QList<QString> wide, narrow;
        for (; i < sortedKeys.size() && sortGroup(parts[sortedKeys[i]]) == group; i++)
            (parts[sortedKeys[i]]->width > layout.wideLimit ? wide : narrow) << sortedKeys[i];
        keys << (wideFirst ? wide + narrow : narrow + wide);
        if (layout.wideOrder != WideFirst && !wide.isEmpty() && !narrow.isEmpty())
            wideFirst = !wideFirst;
    }
    return keys;
}

const QVector<PliLayout> &Pli::findLayouts()
{
    if (!layouts.isEmpty())
        return layouts;

    const QList<int> limits = bom ? wideLimits(parts) : QList<int>() << 0;
    const int maxPageHeight = 2 * pageSizeP(meta, 1);
    for (int limit : limits)
        for (int order = 0; order < (limit ? int(NumWideOrders) : 1); order++) {
            PliLayout layout;
            layout.wideLimit = limit;
            layout.wideOrder = order;
            QList<QString> keys = layoutKeys(layout);
            int height = MaxHeight;
            while (placePli(keys, MaxHeight, height, pliMeta.pack.value(), pliMeta.sort.value(),
                            layout.columns, layout.width, layout.height) == 0) {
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
    QList<QString> keys = layoutKeys(layout);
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

PliLayout Pli::scaledLayout(qreal scale, const ConstrainData &constrain)
{
    // the parts keep the size and the arrangement that is shown
    QHash<QString, PliPart> shown;
    for (auto it = parts.constBegin(); it != parts.constEnd(); ++it) {
        PliPart &copy = shown[it.key()];
        const PliPart *part = it.value();
        copy.width     = part->width;
        copy.height    = part->height;
        copy.leftEdge  = part->leftEdge;
        copy.rightEdge = part->rightEdge;
        copy.left      = part->left;
        copy.bot       = part->bot;
        copy.col       = part->col;
        copy.placed    = part->placed;
    }
    const QVector<PliLayout> shownLayouts = layouts;
    const auto shownOverlaps    = overlaps;
    const int shownColumnHeight = columnHeight;
    const int shownTallest      = tallestPart;

    layouts.clear();
    overlaps.clear();
    tallestPart = 0;
    for (PliPart *part : parts) {
        // from top to bottom: annotation, picture, texts. Only the picture is scaled
        const QList<int> leftEdge = part->leftEdge, rightEdge = part->rightEdge;
        const int above = part->annotWidth ? part->annotHeight + part->partTopMargin : 0;
        const int below = above + part->pixmapHeight;
        if (part->pixmapHeight > 0 && below <= leftEdge.size() && leftEdge.size() == rightEdge.size()) {
            int width = qMax(part->annotWidth, qRound(part->pixmapWidth * scale));
            for (int y = below; y < rightEdge.size(); y++)
                width = qMax(width, rightEdge[y]);
            const int pictureHeight = qMax(1, qRound(part->pixmapHeight * scale));
            part->leftEdge.clear();
            part->rightEdge.clear();
            for (int y = 0; y < above; y++) {
                part->leftEdge  << width - part->annotWidth;
                part->rightEdge << width;
            }
            for (int y = 0; y < pictureHeight; y++) {
                const int from = above + qMin(int(y / scale), part->pixmapHeight - 1);
                part->leftEdge  << qRound(leftEdge[from] * scale);
                part->rightEdge << qRound(rightEdge[from] * scale);
            }
            part->leftEdge  << leftEdge.mid(below);
            part->rightEdge << rightEdge.mid(below);
            part->width  = width;
            part->height = part->leftEdge.size();
        }
        tallestPart = qMax(tallestPart, part->height);
    }

    const PliLayout layout = selectLayout(constrain);

    for (auto it = shown.constBegin(); it != shown.constEnd(); ++it) {
        PliPart *part = parts[it.key()];
        part->width     = it->width;
        part->height    = it->height;
        part->leftEdge  = it->leftEdge;
        part->rightEdge = it->rightEdge;
        part->left      = it->left;
        part->bot       = it->bot;
        part->col       = it->col;
        part->placed    = it->placed;
    }
    layouts      = shownLayouts;
    overlaps     = shownOverlaps;
    columnHeight = shownColumnHeight;
    tallestPart  = shownTallest;
    return layout;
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
