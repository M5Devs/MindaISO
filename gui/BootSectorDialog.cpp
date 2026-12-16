// BootSectorDialog.cpp - view/export/inject the raw 512-byte boot sector.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "BootSectorDialog.h"

#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

BootSectorDialog::BootSectorDialog(const QString &imagePath, QWidget *parent)
    : QDialog(parent), m_imagePath(imagePath)
{
    setWindowTitle(tr("Boot Sector Tools - %1")
                       .arg(QFileInfo(imagePath).fileName()));
    resize(760, 560);

    auto *layout = new QVBoxLayout(this);

    auto *heading = new QLabel(imagePath, this);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    heading->setStyleSheet(QStringLiteral("font-weight: bold;"));
    layout->addWidget(heading);

    m_hex = new QPlainTextEdit(this);
    m_hex->setReadOnly(true);
    m_hex->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_hex->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(m_hex, 1);

    m_preserve = new QCheckBox(
        tr("Preserve BPB bytes 3..61 when injecting a boot sector"), this);
    m_preserve->setChecked(true);
    layout->addWidget(m_preserve);

    m_status = new QLabel(this);
    m_status->setStyleSheet(QStringLiteral("color: #555555;"));
    layout->addWidget(m_status);

    auto *buttons = new QHBoxLayout();
    auto *refreshButton = new QPushButton(tr("Refresh"), this);
    auto *exportButton = new QPushButton(tr("Export .bin..."), this);
    auto *injectButton = new QPushButton(tr("Inject .bin..."), this);
    auto *closeButton = new QPushButton(tr("Close"), this);
    buttons->addWidget(refreshButton);
    buttons->addStretch(1);
    buttons->addWidget(exportButton);
    buttons->addWidget(injectButton);
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);

    connect(refreshButton, &QPushButton::clicked, this,
            &BootSectorDialog::refresh);
    connect(exportButton, &QPushButton::clicked, this,
            &BootSectorDialog::exportSector);
    connect(injectButton, &QPushButton::clicked, this,
            &BootSectorDialog::injectSector);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);

    refresh();
}

void BootSectorDialog::refresh()
{
    unsigned char sector[MINDA_BOOT_SECTOR_SIZE];
    minda_error_t err;
    minda_error_clear(&err);
    const minda_status_t st = minda_read_boot_sector(
        m_imagePath.toUtf8().constData(), sector, &err);
    if (st != MINDA_OK) {
        m_sector.clear();
        m_hex->clear();
        m_status->setText(tr("Cannot read boot sector."));
        showError(st, err);
        return;
    }
    m_sector = QByteArray(reinterpret_cast<const char *>(sector),
                          static_cast<qsizetype>(MINDA_BOOT_SECTOR_SIZE));
    setSector(m_sector);
    m_status->setText(tr("%1 bytes read").arg(m_sector.size()));
}

void BootSectorDialog::setSector(const QByteArray &bytes)
{
    QString text;
    const int size = static_cast<int>(bytes.size());
    for (int offset = 0; offset < size; offset += 16) {
        text += QStringLiteral("%1  ")
                    .arg(offset, 4, 16, QLatin1Char('0'));
        for (int i = 0; i < 16; ++i) {
            if (offset + i < size) {
                const int value =
                    static_cast<unsigned char>(bytes.at(offset + i));
                text += QStringLiteral("%1 ")
                            .arg(value, 2, 16, QLatin1Char('0'));
            } else {
                text += QStringLiteral("   ");
            }
        }
        text += QStringLiteral(" ");
        for (int i = 0; i < 16; ++i) {
            if (offset + i < size) {
                const unsigned char value = static_cast<unsigned char>(
                    bytes.at(offset + i));
                text += (value >= 32 && value < 127)
                            ? QChar(static_cast<ushort>(value))
                            : QLatin1Char('.');
            } else {
                text += QLatin1Char(' ');
            }
        }
        text += QLatin1Char('\n');
    }
    m_hex->setPlainText(text);
}

void BootSectorDialog::exportSector()
{
    if (m_sector.isEmpty()) {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Boot Sector"),
        QFileInfo(m_imagePath).absolutePath() + QStringLiteral("/boot.bin"),
        tr("Boot sector (*.bin);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::critical(this, tr("Export Boot Sector"),
                              tr("Cannot write '%1'").arg(path));
        return;
    }
    if (file.write(m_sector) != m_sector.size()) {
        QMessageBox::critical(this, tr("Export Boot Sector"),
                              tr("Short write to '%1'").arg(path));
        return;
    }
    m_status->setText(tr("Exported %1").arg(path));
}

void BootSectorDialog::injectSector()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Inject Boot Sector"), QFileInfo(m_imagePath).absolutePath(),
        tr("Boot sector (*.bin);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, tr("Inject Boot Sector"),
                              tr("Cannot read '%1'").arg(path));
        return;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.size() != static_cast<qsizetype>(MINDA_BOOT_SECTOR_SIZE)) {
        QMessageBox::critical(
            this, tr("Inject Boot Sector"),
            tr("The boot sector must be exactly %1 bytes (got %2).")
                .arg(MINDA_BOOT_SECTOR_SIZE)
                .arg(bytes.size()));
        return;
    }

    minda_boot_sector_options_t options = minda_boot_sector_options_default();
    options.preserve_bpb = m_preserve->isChecked() ? 1 : 0;
    minda_error_t err;
    minda_error_clear(&err);
    const minda_status_t st = minda_write_boot_sector(
        m_imagePath.toUtf8().constData(),
        reinterpret_cast<const unsigned char *>(bytes.constData()), &options,
        &err);
    if (st != MINDA_OK) {
        showError(st, err);
        return;
    }
    refresh();
    m_status->setText(tr("Injected %1").arg(path));
    emit bootSectorChanged();
}

void BootSectorDialog::showError(minda_status_t status,
                                 const minda_error_t &err)
{
    const QString context = QString::fromUtf8(err.context);
    const QString message = QString::fromUtf8(err.message);
    QString detail = context.isEmpty() ? message
                                       : QStringLiteral("%1: %2").arg(context,
                                                                      message);
    if (detail.isEmpty()) {
        detail = QString::fromLatin1(minda_status_string(status));
    }
    QMessageBox::critical(this, tr("Boot Sector"), detail);
}
