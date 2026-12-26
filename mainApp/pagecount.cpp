/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

#include "pagecount.h"

#include <QSharedPointer>
#include <QtConcurrent>

#include "lpub.h"
#include "options.h"
#include "threadworkers.h"

namespace {

/* FindPageOptions has references to local variables of the caller */
struct CountData
{
    explicit CountData(const FindPageOptions &o) :
        pageSize(o.pageSize), flags(o.flags), modelStack(o.modelStack),
        opts(o.pageNum, o.current, pageSize, flags, modelStack, o.pageDisplayed, o.displayModel, o.updateViewer,
             o.isMirrored, o.printing, o.stepNumber, o.contStepNumber, o.groupStepNumber,
             o.renderModelColour, o.renderParentModel)
    {
    }

    PageSizeData         pageSize;
    FindPageFlags        flags;
    QList<SubmodelStack> modelStack;
    FindPageOptions      opts;
};

bool active = false;
int  drawing = 0;

} // namespace

QFutureWatcher<int> *PageCount::watcher()
{
    static QFutureWatcher<int> *watcher = new QFutureWatcher<int>(qApp);
    return watcher;
}

void PageCount::start(const FindPageOptions &opts, const QString &addLine)
{
    wait();
    const QSharedPointer<CountData> data(new CountData(opts));
    active = true;
    watcher()->setFuture(QtConcurrent::run([data, addLine]() {
        return CountPageWorker::countPage(&lpub->meta, &lpub->ldrawFile, data->opts, addLine);
    }));
}

void PageCount::wait()
{
    if (!active)
        return;
    active = false;
    watcher()->waitForFinished();
}

bool PageCount::isDrawing()
{
    return drawing;
}

PageCount::DrawGuard::DrawGuard()
{
    drawing++;
}

PageCount::DrawGuard::~DrawGuard()
{
    drawing--;
}

bool PageCount::takeResult(int &result)
{
    if (!active || !watcher()->isFinished())
        return false;
    active = false;
    result = watcher()->result();
    return true;
}
