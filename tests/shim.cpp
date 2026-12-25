// SPDX-License-Identifier: GPL-3.0-or-later
// Test only: makes the running Kinoklip look like a future version, before the module attaches.
//   KSHIM=native  a command of its own in File > Export
//   KSHIM=menus   the Export commands have other ids
#include <QAction>
#include <QApplication>
#include <QGenericPlugin>
#include <QMainWindow>
#include <QMenu>
#include <QTimer>

class ShimPlugin : public QGenericPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "shim.json")
public:
    QObject* create(const QString&, const QString&) override
    {
        auto* timer = new QTimer;
        timer->setInterval(5);
        connect(timer, &QTimer::timeout, timer, [timer] {
            for (QWidget* w : QApplication::topLevelWidgets()) {
                for (QMenu* menu : w->findChildren<QMenu*>()) {
                    for (QAction* a : menu->actions()) {
                        if (a->objectName() != QLatin1String("file.export_otio"))
                            continue;
                        if (qgetenv("KSHIM") == "native") {
                            menu->addAction(QStringLiteral("Export Frame…"))->setObjectName(QStringLiteral("file.export_frame"));
                        } else {
                            for (QAction* other : menu->actions())
                                other->setObjectName(QStringLiteral("other.name"));
                        }
                        timer->stop();
                        return;
                    }
                }
            }
        });
        QMetaObject::invokeMethod(timer, qOverload<>(&QTimer::start), Qt::QueuedConnection);
        return timer;
    }
};
#include "shim.moc"
