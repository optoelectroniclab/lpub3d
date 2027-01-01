/****************************************************************************
 *
 * Lets tests drive and inspect a Qt widgets application in the background.
 *
 * This unit does not depend on the application, it is only compiled with
 * CONFIG+=guitest. Call GuiTestServer::start() after the application object
 * was created and has its name. It does nothing without the environment
 * variable GUITEST_SERVER.
 *
 *   GUITEST_SERVER    name of the local socket (Windows: \\.\pipe\<name>)
 *   GUITEST_SETTINGS  folder for the settings, so the settings of the user are
 *                     not changed. They are copied when the folder is empty.
 *
 * The windows are kept outside of the screen and never get the focus.
 *
 * Every request is a line with the fields separated by tabs. The answer ends
 * with a line that contains only a dot:
 *
 *   windows                             visible windows with their texts and buttons
 *   objects <text>                      objects whose name contains the text
 *   grab    <widget> <file>             save an image, "popup" is the open menu, "dialog" the open dialog
 *   call    <object> <method> <args...> invoke a slot, answers with the returned string
 *   post    <object> <method> <args...> same, but does not wait (methods that open a dialog)
 *   trigger <action>                    trigger an action, does not wait
 *   context <widget> <x> <y>            open the context menu at this position, does not wait
 *   key <widget> <key>                  press a key like Del or Ctrl+C, does not wait
 *   drag    <widget> <x> <y> <x2> <y2>  drag with the left mouse button, not the real mouse, a last argument "ctrl" holds Ctrl, "double" is a double click,
 *                                       "press", "move" and "release" do only this step at the second position
 *   items   <graphics view>             tool tip, rectangle and text of the visible graphics items
 *   menu                                items of the open menu, checked ones have a *
 *   select  <item> <sub item> ...       select an item of the open menu
 *   click   <text>                      click a button of the open dialog
 *   quit                                end the application without questions
 *
 * Objects are given with their name, their class (the first one is used) or a
 * path like MainWindow/QTreeWidget/viewport.
 *
 ***************************************************************************/

#ifndef GUITESTSERVER_H
#define GUITESTSERVER_H

#include <QObject>
#include <QStringList>

class QLocalServer;
class QMenu;

class GuiTestServer : public QObject
{
    Q_OBJECT

public:
    static void start();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    explicit GuiTestServer(const QString &name);

    QString execute(const QStringList &request);
    QString invoke(const QStringList &request, bool wait);
    QString selectItem(const QStringList &path);
    static QObject *object(const QString &name);
    static QString  items(const QMenu *menu, int depth);

    QLocalServer *mServer;
};

#endif // GUITESTSERVER_H
