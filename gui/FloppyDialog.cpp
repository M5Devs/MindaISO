// FloppyDialog.cpp - create/format a FAT floppy image.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FloppyDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

FloppyDialog::FloppyDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Create Floppy Image"));
    setMinimumWidth(520);

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();

    m_path = new QLineEdit(this);
    m_path->setText(QDir::homePath() + QStringLiteral("/floppy.img"));
    auto *browseButton = new QPushButton(tr("Browse..."), this);
    auto *pathRow = new QHBoxLayout();
    pathRow->addWidget(m_path, 1);
    pathRow->addWidget(browseButton);
    form->addRow(tr("Image file:"), pathRow);

    m_size = new QComboBox(this);
    m_size->addItem(tr("360 KB (360K)"), MINDA_FLOPPY_360K);
    m_size->addItem(tr("720 KB (720K)"), MINDA_FLOPPY_720K);
    m_size->addItem(tr("1.2 MB (1200K)"), MINDA_FLOPPY_1200K);
    m_size->addItem(tr("1.44 MB (1440K)"), MINDA_FLOPPY_1440K);
    m_size->addItem(tr("2.88 MB (2880K)"), MINDA_FLOPPY_2880K);
    m_size->setCurrentIndex(3);
    form->addRow(tr("Size:"), m_size);

    m_fat = new QComboBox(this);
    m_fat->addItem(tr("Auto (best fit)"), 0);
    m_fat->addItem(tr("FAT12"), 12);
    m_fat->addItem(tr("FAT16"), 16);
    form->addRow(tr("FAT type:"), m_fat);

    m_label = new QLineEdit(QStringLiteral("MINDAISO"), this);
    m_label->setMaxLength(11);
    form->addRow(tr("Volume label:"), m_label);

    m_oem = new QLineEdit(QStringLiteral("MINDAISO"), this);
    m_oem->setMaxLength(8);
    form->addRow(tr("OEM name:"), m_oem);

    m_overwrite = new QCheckBox(tr("Overwrite an existing image"), this);
    form->addRow(QString(), m_overwrite);

    layout->addLayout(form);

    auto *hint = new QLabel(
        tr("The image is formatted as a super-floppy (no partition table). "
           "FAT16 is only possible on media large enough for it."),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color: #666666;"));
    layout->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok |
                                             QDialogButtonBox::Cancel,
                                         this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &FloppyDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(browseButton, &QPushButton::clicked, this, &FloppyDialog::browse);
}

QString FloppyDialog::path() const
{
    return m_path->text().trimmed();
}

int FloppyDialog::sizeValue() const
{
    return m_size->currentData().toInt();
}

int FloppyDialog::fatBits() const
{
    return m_fat->currentData().toInt();
}

QString FloppyDialog::label() const
{
    return m_label->text().trimmed();
}

QString FloppyDialog::oem() const
{
    return m_oem->text().trimmed();
}

bool FloppyDialog::overwrite() const
{
    return m_overwrite->isChecked();
}

void FloppyDialog::browse()
{
    const QString selected = QFileDialog::getSaveFileName(
        this, tr("Create Floppy Image"), m_path->text(),
        tr("Floppy images (*.img *.ima *.vfd);;All files (*)"));
    if (!selected.isEmpty()) {
        m_path->setText(selected);
    }
}

void FloppyDialog::accept()
{
    if (path().isEmpty()) {
        QMessageBox::warning(this, tr("Create Floppy Image"),
                             tr("Choose an output file."));
        return;
    }
    if (QFileInfo::exists(path()) && !overwrite()) {
        QMessageBox::warning(
            this, tr("File exists"),
            tr("'%1' already exists. Enable 'Overwrite an existing image' "
               "or choose another name.")
                .arg(path()));
        return;
    }
    QDialog::accept();
}
