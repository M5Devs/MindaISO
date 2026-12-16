// UiUtils.h - small formatting helpers shared by GUI widgets.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDateTime>
#include <QString>
#include <QtGlobal>

inline QString mindaHumanSize(quint64 bytes)
{
    static const char *units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 5) {
        value /= 1024.0;
        ++unit;
    }
    const int decimals = (unit == 0 || value >= 100.0) ? 0 : 1;
    return QStringLiteral("%1 %2")
        .arg(QString::number(value, 'f', decimals),
             QString::fromLatin1(units[unit]));
}

inline QString mindaFormatTimestamp(qint64 seconds)
{
    if (seconds <= 0) {
        return QStringLiteral("-");
    }
    return QDateTime::fromSecsSinceEpoch(seconds).toString(
        QStringLiteral("yyyy-MM-dd HH:mm"));
}
