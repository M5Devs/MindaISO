// main.cpp - MindaISO-GUI entry point.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MainWindow.h"
#include "Worker.h"
#include "mindaiso.h"

#include <QApplication>
#include <QCoreApplication>
#include <QIcon>
#include <QMetaType>
#include <QSize>
#include <QString>
#include <QTimer>

namespace {

QIcon loadApplicationIcon()
{
    QIcon icon;
    constexpr int sizes[] = {16, 32, 48, 128, 256, 512};
    for (int size : sizes) {
        icon.addFile(QStringLiteral(":/icons/mindaiso-%1.png").arg(size),
                     QSize(size, size));
    }
    return icon;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("MindaISO"));
    QApplication::setApplicationVersion(
        QString::fromLatin1(minda_version_string()));
    QApplication::setOrganizationName(QStringLiteral("MindaISO"));
    QApplication::setWindowIcon(loadApplicationIcon());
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
