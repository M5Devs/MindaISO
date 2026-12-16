// main.cpp - MindaISO-GUI entry point.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MainWindow.h"
#include "Worker.h"
#include "mindaiso.h"

#include <QApplication>
#include <QCoreApplication>
#include <QMetaType>
#include <QString>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("MindaISO"));
    QApplication::setApplicationVersion(
        QString::fromLatin1(minda_version_string()));
    QApplication::setOrganizationName(QStringLiteral("MindaISO"));
    QApplication::setStyle(QStringLiteral("Fusion"));

    qRegisterMetaType<JobResult>("JobResult");

    MainWindow window;
    window.show();

    for (int i = 1; i < argc; ++i) {
        const QString argument = QString::fromLocal8Bit(argv[i]);
        if (!argument.startsWith(QLatin1Char('-'))) {
            window.openPath(argument);
            break;
        }
    }

    if (qEnvironmentVariableIsSet("MINDAISO_GUI_SMOKE")) {
        QTimer::singleShot(2500, &app, []() { QCoreApplication::quit(); });
    }

    return app.exec();
}
