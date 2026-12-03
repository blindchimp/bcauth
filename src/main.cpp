#include "app/AppController.h"

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("Material"));
    QCoreApplication::setOrganizationName(QStringLiteral("bcauth"));
    QCoreApplication::setApplicationName(QStringLiteral("bcauth"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1"));

    // Give the window/taskbar a real icon on Linux. The desktop file name lets
    // Wayland compositors match the window to bcauth.desktop (and its icon).
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
    QGuiApplication::setDesktopFileName(QStringLiteral("bcauth"));

    AppController controller;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("app"), &controller);

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed,
        &app, []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("BcauthApp"), QStringLiteral("Main"));

    return app.exec();
}
