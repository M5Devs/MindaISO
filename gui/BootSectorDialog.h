// BootSectorDialog.h - view/export/inject the raw 512-byte boot sector.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mindaiso.h"

#include <QByteArray>
#include <QDialog>

class QCheckBox;
class QLabel;
class QPlainTextEdit;

class BootSectorDialog : public QDialog {
    Q_OBJECT
public:
    explicit BootSectorDialog(const QString &imagePath,
                              QWidget *parent = nullptr);

signals:
    void bootSectorChanged();

private slots:
    void refresh();
    void exportSector();
    void injectSector();

private:
    void setSector(const QByteArray &data);
    void showError(minda_status_t status, const minda_error_t &err);

    QString m_imagePath;
    QPlainTextEdit *m_hex = nullptr;
    QCheckBox *m_preserve = nullptr;
    QLabel *m_status = nullptr;
    QByteArray m_sector;
};
