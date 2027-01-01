/****************************************************************************
 *
 * This file is part of LPub3D. It is distributed under the terms of the GNU Public Licence (GPL)
 * version 3, see the file LICENSE.GPL.
 *
 ***************************************************************************/

/****************************************************************************
 *
 * When a page is drawn again, its steps are deleted first, but their images stay
 * on the screen until the new ones are complete. In this time the program waits
 * for its background work and processes events, so an old image could be clicked
 * that uses its deleted step.
 *
 ***************************************************************************/

#ifndef PAGEINPUT_H
#define PAGEINPUT_H

#include <QEventLoop>

class QGraphicsScene;

namespace PageInput
{
    /* the steps of the page are deleted: its images do not get mouse and key events any more */
    void block(QGraphicsScene *scene);

    /* the old images are deleted */
    void unblock(QGraphicsScene *scene);

    /*
     * What to process while waiting. Mouse and key events are kept until the page is drawn,
     * except if it is exported or pages are turned continuously, which can be cancelled.
     */
    QEventLoop::ProcessEventsFlags waitFlags();
}

#endif // PAGEINPUT_H
