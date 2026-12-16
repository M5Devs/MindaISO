// InfoPanel.h - summary panel for the currently open image.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mindaiso.h"

#include <QString>
#include <QWidget>

class QLabel;

class InfoPanel : public QWidget {
    Q_OBJECT
public:
    explicit InfoPanel(QWidget *parent = nullptr);

    void setInfo(const QString &path, const minda_image_info_t &info);
    void clear();

private:
    QLabel *m_format = nullptr;
    QLabel *m_label = nullptr;
    QLabel *m_size = nullptr;
    QLabel *m_system = nullptr;
    QLabel *m_boot = nullptr;
    QLabel *m_sectors = nullptr;
    QLabel *m_tracks = nullptr;
};
