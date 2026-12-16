// FloppyDialog.h - create/format a FAT floppy image.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mindaiso.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;

class FloppyDialog : public QDialog {
    Q_OBJECT
public:
    explicit FloppyDialog(QWidget *parent = nullptr);

    QString path() const;
    int sizeValue() const;
    int fatBits() const;
    QString label() const;
    QString oem() const;
    bool overwrite() const;

public slots:
    void accept() override;

private slots:
    void browse();

private:
    QLineEdit *m_path = nullptr;
    QComboBox *m_size = nullptr;
    QComboBox *m_fat = nullptr;
    QLineEdit *m_label = nullptr;
    QLineEdit *m_oem = nullptr;
    QCheckBox *m_overwrite = nullptr;
};
