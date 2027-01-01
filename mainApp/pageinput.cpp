/****************************************************************************
 *
 * This file is part of LPub3D. It is distributed under the terms of the GNU Public Licence (GPL)
 * version 3, see the file LICENSE.GPL.
 *
 ***************************************************************************/

#include "pageinput.h"

#include <QEvent>
#include <QGraphicsScene>

#include "lpub.h"

namespace {

QGraphicsScene *blockedScene = nullptr;

class Blocker : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object != blockedScene)
            return false;
        switch (event->type()) {
        case QEvent::GraphicsSceneMousePress:
        case QEvent::GraphicsSceneMouseMove:
        case QEvent::GraphicsSceneMouseRelease:
        case QEvent::GraphicsSceneMouseDoubleClick:
        case QEvent::GraphicsSceneContextMenu:
        case QEvent::GraphicsSceneHoverMove:
        case QEvent::GraphicsSceneHelp:
        case QEvent::GraphicsSceneWheel:
        case QEvent::GraphicsSceneDragEnter:
        case QEvent::GraphicsSceneDragMove:
        case QEvent::GraphicsSceneDrop:
        case QEvent::Leave:
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
            return true;
        default:
            return false;
        }
    }
};

} // namespace

void PageInput::block(QGraphicsScene *scene)
{
    static QGraphicsScene *filtered = nullptr;
    if (filtered != scene) {
        scene->installEventFilter(new Blocker(scene));
        filtered = scene;
    }
    blockedScene = scene;
}

void PageInput::unblock(QGraphicsScene *scene)
{
    if (blockedScene == scene)
        blockedScene = nullptr;
}

QEventLoop::ProcessEventsFlags PageInput::waitFlags()
{
    return Gui::exporting() || Gui::ContinuousPage() ? QEventLoop::AllEvents : QEventLoop::ExcludeUserInputEvents;
}
