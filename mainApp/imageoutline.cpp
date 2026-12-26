/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "imageoutline.h"

#include <QVector>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

const float Infinite = 1e20f;

/* squared distance transform of a row or column (Felzenszwalb and Huttenlocher) */
void transformLine(const QVector<float> &f, int n, QVector<float> &d, QVector<int> &v, QVector<float> &z)
{
    int k = 0;
    v[0] = 0;
    z[0] = -std::numeric_limits<float>::max();
    z[1] =  std::numeric_limits<float>::max();
    for (int q = 1; q < n; q++) {
        float s;
        while (true) {
            const int p = v[k];
            s = ((f[q] + float(q) * q) - (f[p] + float(p) * p)) / (2.0f * (q - p));
            if (s > z[k] || k == 0)
                break;
            k--;
        }
        if (s <= z[k])          // only possible for k == 0
            s = z[k];
        k++;
        v[k] = q;
        z[k] = s;
        z[k + 1] = std::numeric_limits<float>::max();
    }
    k = 0;
    for (int q = 0; q < n; q++) {
        while (z[k + 1] < q)
            k++;
        const float dx = float(q - v[k]);
        d[q] = dx * dx + f[v[k]];
    }
}

/* distance of every pixel to the nearest pixel that is set */
QVector<float> distances(const QVector<uchar> &set, int width, int height)
{
    QVector<float> result(width * height);
    for (int i = 0; i < result.size(); i++)
        result[i] = set[i] ? 0.0f : Infinite;

    const int n = std::max(width, height);
    QVector<float> f(n), d(n), z(n + 1);
    QVector<int> v(n);
    for (int x = 0; x < width; x++) {
        for (int y = 0; y < height; y++)
            f[y] = result[y * width + x];
        transformLine(f, height, d, v, z);
        for (int y = 0; y < height; y++)
            result[y * width + x] = d[y];
    }
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++)
            f[x] = result[y * width + x];
        transformLine(f, width, d, v, z);
        for (int x = 0; x < width; x++)
            result[y * width + x] = std::sqrt(d[x]);
    }
    return result;
}

/* remove specks, e.g. of parts that are visible through small gaps */
void removeSmallAreas(QVector<uchar> &set, int width, int height, int minimum)
{
    QVector<uchar> visited(set.size(), 0);
    QVector<int> area, best;
    bool found = false;
    for (int start = 0; start < set.size(); start++) {
        if (!set[start] || visited[start])
            continue;
        area.clear();
        area << start;
        visited[start] = 1;
        for (int i = 0; i < area.size(); i++) {
            const int x = area[i] % width, y = area[i] / width;
            const int neighbours[4] = { x > 0 ? area[i] - 1 : -1, x < width - 1 ? area[i] + 1 : -1,
                                        y > 0 ? area[i] - width : -1, y < height - 1 ? area[i] + width : -1 };
            for (int next : neighbours) {
                if (next >= 0 && set[next] && !visited[next]) {
                    visited[next] = 1;
                    area << next;
                }
            }
        }
        if (area.size() >= minimum) {
            found = true;
        } else {
            if (area.size() > best.size())
                best = area;
            for (int i : area)
                set[i] = 0;
        }
    }
    if (!found)                 // keep the largest if all are small
        for (int i : best)
            set[i] = 1;
}

} // namespace

QImage ImageOutline::mask(const QImage &render)
{
    const QImage image = render.convertToFormat(QImage::Format_ARGB32);
    QImage result(image.size(), QImage::Format_Grayscale8);
    result.fill(0);
    for (int y = 0; y < image.height(); y++) {
        const QRgb *source = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        uchar *target = result.scanLine(y);
        for (int x = 0; x < image.width(); x++) {
            const QRgb c = source[x];
            if (qAlpha(c) > 127 && qBlue(c) - (qRed(c) + qGreen(c)) / 2 > 40)
                target[x] = 255;
        }
    }
    return result;
}

QPointF ImageOutline::visibleCenter(const QImage &mask, const QPointF &defaultValue)
{
    const QImage grey = mask.convertToFormat(QImage::Format_Grayscale8);
    double sumX = 0, sumY = 0;
    qint64 count = 0;
    for (int y = 0; y < grey.height(); y++) {
        const uchar *line = grey.constScanLine(y);
        for (int x = 0; x < grey.width(); x++) {
            if (line[x] > 127) {
                sumX += x;
                sumY += y;
                count++;
            }
        }
    }
    if (!count)
        return defaultValue;

    const double centerX = sumX / count, centerY = sumY / count;
    double nearest = std::numeric_limits<double>::max();
    QPointF result = defaultValue;
    for (int y = 0; y < grey.height(); y++) {
        const uchar *line = grey.constScanLine(y);
        for (int x = 0; x < grey.width(); x++) {
            const double distance = (x - centerX) * (x - centerX) + (y - centerY) * (y - centerY);
            if (line[x] > 127 && distance < nearest) {
                nearest = distance;
                result = QPointF((x + 0.5) / grey.width(), (y + 0.5) / grey.height());
            }
        }
    }
    return result;
}

QImage ImageOutline::outline(const QImage &mask, const QColor &color, qreal thickness, QPoint &offset)
{
    const float line    = float(std::max<qreal>(1.0, thickness));
    const float border  = std::max(1.0f, line * 0.4f);
    const float closing = std::max(2.0f, line * 0.75f);     // gaps by the edge lines of the parts
    const int   margin  = int(std::ceil(line + border + closing)) + 2;

    const QImage grey = mask.convertToFormat(QImage::Format_Grayscale8);
    const int width = grey.width() + 2 * margin, height = grey.height() + 2 * margin;
    offset = QPoint(-margin, -margin);

    QVector<uchar> set(width * height, 0);
    bool empty = true;
    for (int y = 0; y < grey.height(); y++) {
        const uchar *source = grey.constScanLine(y);
        uchar *target = set.data() + (y + margin) * width + margin;
        for (int x = 0; x < grey.width(); x++) {
            if (source[x] > 127) {
                target[x] = 1;
                empty = false;
            }
        }
    }
    if (empty)
        return QImage();

    // close gaps
    QVector<float> distance = distances(set, width, height);
    for (int i = 0; i < set.size(); i++)
        set[i] = distance[i] > closing;
    distance = distances(set, width, height);
    for (int i = 0; i < set.size(); i++)
        set[i] = distance[i] > closing;
    removeSmallAreas(set, width, height, int(4 * line * line));
    distance = distances(set, width, height);

    QImage result(width, height, QImage::Format_ARGB32);
    result.fill(Qt::transparent);
    const float opacity = float(color.alphaF());
    for (int y = 0; y < height; y++) {
        QRgb *target = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < width; x++) {
            const float d = distance[y * width + x];
            if (d <= 0.0f || d > line + border + 0.5f)
                continue;
            // part of the pixel that is covered by the line and by the line with its border
            const float inner = std::clamp(line - d + 0.5f, 0.0f, 1.0f);
            const float outer = std::clamp(line + border - d + 0.5f, 0.0f, 1.0f) * 0.85f;
            const float alpha = std::max(inner, outer);
            const auto mix = [&](int channel) {
                return int(std::lround(inner * channel + (1.0f - inner) * 255));
            };
            target[x] = qRgba(mix(color.red()), mix(color.green()), mix(color.blue()),
                              int(std::lround(255 * alpha * opacity)));
        }
    }
    return result;
}
