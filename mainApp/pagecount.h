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
 * Counts the pages after the displayed page in the background.
 *
 * Only one count is active. It uses the model file, so wait() must be called
 * before the models are changed and before the pages are drawn again.
 *
 ***************************************************************************/

#ifndef PAGECOUNT_H
#define PAGECOUNT_H

#include <QFutureWatcher>
#include <QString>

class FindPageOptions;

namespace PageCount
{
    /* emits finished() when the pages are counted */
    QFutureWatcher<int> *watcher();

    /* continue to count where findPage stopped, makes a copy of the options */
    void start(const FindPageOptions &opts, const QString &addLine);

    /* End a running count. Its result is not used. */
    void wait();

    /*
     * Drawing a page processes events. Another page must not be drawn meanwhile, so functions
     * that are called by a timer have to wait until this is false.
     */
    bool isDrawing();

    class DrawGuard
    {
    public:
        DrawGuard();
        ~DrawGuard();
    };

    /* The result of a finished count, false if there is none or wait() was called */
    bool takeResult(int &result);
}

#endif // PAGECOUNT_H
