#include "guitestserver.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QKeyEvent>
#include <QGraphicsItem>
#include <QCursor>
#include <QGraphicsView>
#include <QLabel>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMessageBox>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

const QPoint Outside(-20000, -20000);

void spin(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

QString plain(QString text)
{
    return text.remove('&');
}

} // namespace

void GuiTestServer::start()
{
    const QString name = qEnvironmentVariable("GUITEST_SERVER");
    if (name.isEmpty())
        return;

    const QString folder = qEnvironmentVariable("GUITEST_SETTINGS");
    if (!folder.isEmpty()) {
        QDir().mkpath(folder);
        const bool copy = QDir(folder).isEmpty();
        QSettings user;
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
        QSettings::setDefaultFormat(QSettings::IniFormat);
        if (copy) {
            QSettings settings;
            const QStringList keys = user.allKeys();
            for (const QString &key : keys)
                settings.setValue(key, user.value(key));
        }
    }
    // system dialogs cannot be operated by the test and would open on the desktop
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    new GuiTestServer(name);
}

GuiTestServer::GuiTestServer(const QString &name) : QObject(qApp), mServer(new QLocalServer(this))
{
    qApp->installEventFilter(this);
    mServer->setSocketOptions(QLocalServer::UserAccessOption);
    if (!mServer->listen(name))
        qWarning("GUI test server: %s", qPrintable(mServer->errorString()));

    connect(mServer, &QLocalServer::newConnection, this, [this]() {
        QLocalSocket *socket = mServer->nextPendingConnection();
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket]() {
            QPointer<QLocalSocket> guard(socket);
            while (guard && guard->canReadLine()) {
                const QString line = QString::fromUtf8(guard->readLine()).remove('\r').remove('\n');
                const QString answer = execute(line.split('\t'));
                if (guard) {
                    guard->write((answer + "\n.\n").toUtf8());
                    guard->flush();
                }
            }
        });
    });
}

bool GuiTestServer::eventFilter(QObject *object, QEvent *event)
{
    QWidget *widget = object->isWidgetType() ? static_cast<QWidget *>(object) : nullptr;
    if (widget && widget->isWindow()) {
        switch (event->type()) {
        case QEvent::Polish:
            widget->setAttribute(Qt::WA_ShowWithoutActivating);
            break;
#ifdef Q_OS_WIN
        case QEvent::WinIdChange:
            if (widget->internalWinId()) {
                const HWND window = reinterpret_cast<HWND>(widget->internalWinId());
                SetWindowLongPtrW(window, GWL_EXSTYLE,
                                  GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW);
            }
            break;
#endif
        case QEvent::Show:
        case QEvent::Move:
            if (widget->pos().x() > Outside.x() / 2)
                widget->move(Outside);
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(object, event);
}

QObject *GuiTestServer::object(const QString &name)
{
    if (name == QLatin1String("popup"))
        return QApplication::activePopupWidget();
    if (name == QLatin1String("dialog"))
        return QApplication::activeModalWidget();
    if (name.contains('/')) {
        QObject *parent = object(name.section('/', 0, -2));
        const QString last = name.section('/', -1);
        if (!parent)
            return nullptr;
        if (last == QLatin1String("viewport"))
            if (QAbstractScrollArea *area = qobject_cast<QAbstractScrollArea *>(parent))
                return area->viewport();
        if (QObject *child = parent->findChild<QObject *>(last))
            return child;
        for (QObject *child : parent->findChildren<QObject *>())
            if (last == QLatin1String(child->metaObject()->className()))
                return child;
        return nullptr;
    }
    const QWidgetList windows = QApplication::topLevelWidgets();
    for (QWidget *window : windows) {
        if (window->objectName() == name)
            return window;
        if (QObject *child = window->findChild<QObject *>(name))
            return child;
    }
    for (QWidget *window : windows) {
        if (name == QLatin1String(window->metaObject()->className()))
            return window;
        for (QObject *child : window->findChildren<QObject *>())
            if (name == QLatin1String(child->metaObject()->className()))
                return child;
    }
    return nullptr;
}

QString GuiTestServer::items(const QMenu *menu, int depth)
{
    QString result;
    const QList<QAction *> actions = menu->actions();
    for (const QAction *action : actions) {
        if (action->isSeparator() || !action->isVisible())
            continue;
        result += QString(depth * 2, ' ') + (action->isChecked() ? "*" : "") + plain(action->text()) +
                  (action->isEnabled() ? "" : " (disabled)") + "\n";
        if (action->menu())
            result += items(action->menu(), depth + 1);
    }
    return result;
}

QString GuiTestServer::selectItem(const QStringList &path)
{
    QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    for (int i = 0; i < path.size(); i++) {
        QAction *found = nullptr;
        const QList<QAction *> actions = menu ? menu->actions() : QList<QAction *>();
        for (QAction *action : actions)
            if (plain(action->text()) == path[i])
                found = action;
        if (!found)
            return "error: no item " + path[i];
        if (!found->isEnabled())
            return "error: disabled " + path[i];
        menu->setActiveAction(found);
        spin(300);
        if (i + 1 < path.size()) {
            menu = found->menu();
            continue;
        }
        // the item may open a dialog, so do not wait
        QPointer<QMenu> target(menu);
        QTimer::singleShot(0, this, [target]() {
            if (target) {
                QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QCoreApplication::sendEvent(target, &press);
            }
        });
    }
    return "ok";
}

QString GuiTestServer::invoke(const QStringList &request, bool wait)
{
    QObject *target = request.size() > 2 ? object(request[1]) : nullptr;
    if (!target)
        return "error: no object";
    const QStringList values = request.mid(3);
    for (int i = 0; i < target->metaObject()->methodCount(); i++) {
        const QMetaMethod method = target->metaObject()->method(i);
        if (method.name() != request[2].toLatin1() || method.parameterCount() != values.size())
            continue;
        QVariantList arguments;
        QGenericArgument generic[5];
        const QList<QByteArray> types = method.parameterTypes();
        bool valid = values.size() <= 5;
        for (int k = 0; valid && k < values.size(); k++) {
            QVariant value(values[k]);
            if (types[k] == "QList<int>" || types[k] == "QVector<int>") {
                // numbers separated by commas
                QList<int> numbers;
                for (const QString &number : values[k].split(',', Qt::SkipEmptyParts))
                    numbers << number.toInt();
                value = QVariant::fromValue(numbers);
            } else {
                valid = value.convert(QMetaType::fromName(types[k]));
            }
            arguments << value;
        }
        if (!valid)
            continue;
        for (int k = 0; k < arguments.size(); k++)
            generic[k] = QGenericArgument(types[k].constData(), arguments[k].constData());
        QString result = "ok";
        const bool returnsText = wait && method.returnMetaType() == QMetaType::fromType<QString>();
        const bool done = returnsText
                ? method.invoke(target, Qt::DirectConnection, QGenericReturnArgument("QString", &result),
                                generic[0], generic[1], generic[2], generic[3], generic[4])
                : method.invoke(target, wait ? Qt::DirectConnection : Qt::QueuedConnection,
                                generic[0], generic[1], generic[2], generic[3], generic[4]);
        return done ? result : QString("error: cannot invoke");
    }
    return "error: no method";
}

QString GuiTestServer::execute(const QStringList &request)
{
    const QString command = request[0];
    const QString name = request.value(1);

    if (command == "windows") {
        QString result;
        const QWidgetList windows = QApplication::topLevelWidgets();
        for (QWidget *window : windows) {
            if (!window->isVisible())
                continue;
            result += QString("%1 \"%2\" %3%4\n").arg(window->metaObject()->className(), window->windowTitle(),
                                                      window->objectName(), window->isModal() ? " modal" : "");
            if (!window->isModal())
                continue;
            for (const QLabel *label : window->findChildren<QLabel *>())
                if (label->isVisible() && !label->text().isEmpty())
                    result += "  text: " + label->text() + "\n";
            for (const QAbstractButton *button : window->findChildren<QAbstractButton *>())
                if (button->isVisible() && !button->text().isEmpty())
                    result += "  button: " + plain(button->text()) + "\n";
        }
        return result;
    }
    if (command == "objects") {
        QString result;
        const QWidgetList windows = QApplication::topLevelWidgets();
        for (QWidget *window : windows)
            for (const QObject *child : window->findChildren<QObject *>())
                if (!child->objectName().isEmpty() && child->objectName().contains(name, Qt::CaseInsensitive))
                    result += QString("%1 %2\n").arg(child->objectName(), child->metaObject()->className());
        return result;
    }
    if (command == "grab") {
        QWidget *widget = qobject_cast<QWidget *>(object(name));
        return widget && widget->grab().save(request.value(2)) ? "ok" : "error: no image";
    }
    if (command == "cursor") { // view, text of a tooltip, file: save the mouse cursor of this item
        const QGraphicsView *view = qobject_cast<QGraphicsView *>(object(name));
        if (!view || !view->scene())
            return "error: no view";
        const QList<QGraphicsItem *> items = view->scene()->items();
        for (const QGraphicsItem *item : items)
            if (item->isVisible() && item->toolTip().contains(request.value(2)))
                return item->cursor().pixmap().save(request.value(3)) ? "ok" : "error: no picture";
        return "error: no item";
    }
    if (command == "call" || command == "post")
        return invoke(request, command == "call");
    if (command == "trigger") {
        QAction *action = qobject_cast<QAction *>(object(name));
        if (!action)
            return "error: no action";
        if (!action->isEnabled())
            return "error: disabled";
        QTimer::singleShot(0, action, &QAction::trigger);
        return "ok";
    }
    if (command == "context") {
        QWidget *widget = qobject_cast<QWidget *>(object(name));
        if (!widget)
            return "error: no widget";
        const QPoint position(request.value(2).toInt(), request.value(3).toInt());
        QCoreApplication::postEvent(widget, new QContextMenuEvent(QContextMenuEvent::Mouse, position,
                                                                  widget->mapToGlobal(position)));
        return "ok";
    }
    if (command == "key") { // widget, key as in QKeySequence: also works if the window is in the background
        QWidget *widget = qobject_cast<QWidget *>(object(name));
        const QKeySequence keys(request.value(2), QKeySequence::PortableText);
        if (!widget || keys.isEmpty())
            return "error: no widget or key";
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
        const int key = keys[0].key();
        const Qt::KeyboardModifiers modifiers = keys[0].keyboardModifiers();
#else
        const int key = keys[0] & ~int(Qt::KeyboardModifierMask);
        const Qt::KeyboardModifiers modifiers = Qt::KeyboardModifiers(keys[0] & int(Qt::KeyboardModifierMask));
#endif
        QCoreApplication::postEvent(widget, new QFocusEvent(QEvent::FocusIn));
        QCoreApplication::postEvent(widget, new QKeyEvent(QEvent::KeyPress, key, modifiers));
        QCoreApplication::postEvent(widget, new QKeyEvent(QEvent::KeyRelease, key, modifiers));
        return QString("ok %1 to %2").arg(key, 0, 16).arg(widget->metaObject()->className());
    }
    if (command == "drag") {
        // without movement it is a mouse click
        QWidget *widget = qobject_cast<QWidget *>(object(name));
        if (!widget || request.size() < 6)
            return "error: no widget";
        const QPoint from(request[2].toInt(), request[3].toInt()), to(request[4].toInt(), request[5].toInt());
        const Qt::KeyboardModifiers modifiers = request.value(6) == "ctrl" ? Qt::ControlModifier : Qt::NoModifier;
        const auto post = [widget, modifiers](QEvent::Type type, const QPoint &position, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QCoreApplication::postEvent(widget, new QMouseEvent(type, position, widget->mapToGlobal(position),
                                                                button, buttons, modifiers));
        };
        if (request.value(6) == "right") {
            post(QEvent::MouseButtonPress, from, Qt::RightButton, Qt::RightButton);
            post(QEvent::MouseButtonRelease, to, Qt::RightButton, Qt::NoButton);
            return "ok";
        }
        if (request.value(6) == "press" || request.value(6) == "move" || request.value(6) == "release") {
            const bool press = request.value(6) == "press", move = request.value(6) == "move";
            post(press ? QEvent::MouseButtonPress : move ? QEvent::MouseMove : QEvent::MouseButtonRelease, to,
                 move ? Qt::NoButton : Qt::LeftButton, press || move ? Qt::LeftButton : Qt::NoButton);
            return "ok";
        }
        if (request.value(6) == "double") {
            post(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
            post(QEvent::MouseButtonRelease, from, Qt::LeftButton, Qt::NoButton);
            post(QEvent::MouseButtonDblClick, from, Qt::LeftButton, Qt::LeftButton);
            post(QEvent::MouseButtonRelease, from, Qt::LeftButton, Qt::NoButton);
            return "ok";
        }
        const Qt::MouseButton button = request.value(6) == "middle" ? Qt::MiddleButton : Qt::LeftButton;
        post(QEvent::MouseButtonPress, from, button, button);
        const int steps = from == to ? 0 : 10;
        for (int i = 1; i <= steps; i++)
            post(QEvent::MouseMove, from + (to - from) * i / steps, Qt::NoButton, button);
        post(QEvent::MouseButtonRelease, to, button, Qt::NoButton);
        return "ok";
    }
    if (command == "wheel") { // widget, x, y, steps
        QWidget *widget = qobject_cast<QWidget *>(object(name));
        if (!widget || request.size() < 5)
            return "error: no widget";
        const QPoint position(request[2].toInt(), request[3].toInt());
        const int steps = request[4].toInt();
        for (int i = 0; i < qAbs(steps); i++)
            QCoreApplication::postEvent(widget, new QWheelEvent(position, widget->mapToGlobal(position), QPoint(),
                                                                QPoint(0, steps > 0 ? 120 : -120), Qt::NoButton,
                                                                Qt::NoModifier, Qt::NoScrollPhase, false));
        return "ok";
    }
    if (command == "items") {
        const QGraphicsView *view = qobject_cast<QGraphicsView *>(object(name));
        if (!view || !view->scene())
            return "error: no view";
        QString result;
        const QList<QGraphicsItem *> items = view->scene()->items();
        for (const QGraphicsItem *item : items) {
            if (item->toolTip().isEmpty() || !item->isVisible())
                continue;
            const QRect rect = view->mapFromScene(item->sceneBoundingRect()).boundingRect();
            const QGraphicsTextItem *text = dynamic_cast<const QGraphicsTextItem *>(item);
            result += QString("%1\t%2\t%3\t%4\t%5\t%6\n").arg(item->toolTip().simplified()).arg(rect.left()).arg(rect.top())
                                                      .arg(rect.width()).arg(rect.height())
                                                      .arg(text ? text->toPlainText().simplified() : QString());
        }
        return result;
    }
    if (command == "menu") {
        const QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        return menu ? items(menu, 0) : "error: no menu";
    }
    if (command == "select")
        return selectItem(request.mid(1));
    if (command == "click") {
        const QWidget *dialog = QApplication::activeModalWidget();
        if (dialog)
            for (QAbstractButton *button : dialog->findChildren<QAbstractButton *>())
                if (plain(button->text()) == name) {
                    QTimer::singleShot(0, button, &QAbstractButton::click);
                    return "ok";
                }
        return "error: no button";
    }
    if (command == "quit") {
        QTimer::singleShot(100, []() { _Exit(0); });
        return "ok";
    }
    return "error: unknown command";
}
