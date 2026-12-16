// InfoPanel.cpp - summary panel for the currently open image.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InfoPanel.h"

#include "UiUtils.h"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QStringList>
#include <QVBoxLayout>

namespace {
constexpr bool gplModulesEnabled()
{
#ifdef MINDA_ENABLE_GPL
    return true;
#else
    return false;
#endif
}
} // namespace

InfoPanel::InfoPanel(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *bar = new QFrame(this);
    bar->setFrameShape(QFrame::StyledPanel);
    bar->setObjectName(QStringLiteral("InfoBar"));
    auto *grid = new QGridLayout(bar);
    grid->setContentsMargins(8, 4, 8, 4);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(2);

    m_format = new QLabel(this);
    m_label = new QLabel(this);
    m_size = new QLabel(this);
    m_system = new QLabel(this);
    m_boot = new QLabel(this);
    m_sectors = new QLabel(this);
    m_tracks = new QLabel(this);

    for (QLabel *label : {m_format, m_label, m_size, m_system, m_boot,
                          m_sectors, m_tracks}) {
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setWordWrap(false);
    }
    m_format->setStyleSheet(QStringLiteral("font-weight: bold;"));
    m_boot->setAlignment(Qt::AlignCenter);
    m_boot->setMinimumHeight(24);

    grid->addWidget(m_format, 0, 0);
    grid->addWidget(m_label, 0, 1);
    grid->addWidget(m_size, 0, 2);
    grid->addWidget(m_boot, 0, 3);
    grid->addWidget(m_system, 1, 0);
    grid->addWidget(m_sectors, 1, 1);
    grid->addWidget(m_tracks, 1, 2);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);

    layout->addWidget(bar);
    clear();
}

void InfoPanel::clear()
{
    setToolTip(QString());
    m_format->setText(tr("Format: -"));
    m_label->setText(tr("Label: -"));
    m_size->setText(tr("Size: -"));
    m_system->setText(tr("System: -"));
    m_sectors->setText(tr("Sectors: -"));
    m_tracks->setText(tr("Media: -"));
    m_boot->setText(tr("No image"));
    m_boot->setToolTip(QString());
    m_boot->setStyleSheet(QStringLiteral(
        "QLabel { background: #eeeeee; color: #555555; border: 1px solid "
        "#cccccc; border-radius: 4px; padding: 3px 8px; }"));
}

void InfoPanel::setInfo(const QString &path, const minda_image_info_t &info)
{
    setToolTip(path);
    m_format->setText(
        tr("Format: %1")
            .arg(QString::fromLatin1(minda_format_name(info.format))
                     .toUpper()));
    m_label->setText(
        tr("Label: %1")
            .arg(info.volume_label[0] != '\0'
                     ? QString::fromUtf8(info.volume_label)
                     : tr("(none)")));
    m_size->setText(tr("Size: %1").arg(mindaHumanSize(info.size_bytes)));
    m_system->setText(
        tr("System: %1")
            .arg(info.system_id[0] != '\0'
                     ? QString::fromUtf8(info.system_id)
                     : QStringLiteral("-")));

    if (info.sector_size != 0 && info.sector_count != 0) {
        m_sectors->setText(tr("Sectors: %1 B x %2")
                               .arg(info.sector_size)
                               .arg(info.sector_count));
    } else {
        m_sectors->setText(tr("Sectors: -"));
    }

    if (info.format == MINDA_FORMAT_FLOPPY) {
        int sectorsPerTrack = 0;
        switch (info.sector_count) {
        case 720:
            sectorsPerTrack = 9;
            break;
        case 1440:
            sectorsPerTrack = 9;
            break;
        case 2400:
            sectorsPerTrack = 15;
            break;
        case 2880:
            sectorsPerTrack = 18;
            break;
        case 5760:
            sectorsPerTrack = 36;
            break;
        default:
            break;
        }
        if (sectorsPerTrack > 0) {
            const uint64_t cylinders =
                info.sector_count /
                (static_cast<uint64_t>(2) *
                 static_cast<uint64_t>(sectorsPerTrack));
            m_tracks->setText(
                tr("Geometry: %1x2x%2")
                    .arg(static_cast<qulonglong>(cylinders))
                    .arg(sectorsPerTrack));
            m_tracks->setToolTip(
                tr("%1 cylinders, 2 heads, %2 sectors/track")
                    .arg(static_cast<qulonglong>(cylinders))
                    .arg(sectorsPerTrack));
        } else {
            m_tracks->setText(tr("Media: Floppy (FAT)"));
            m_tracks->setToolTip(QString());
        }
        m_boot->setText(info.is_bootable ? tr("Bootable")
                                          : tr("Floppy"));
        m_boot->setToolTip(info.is_bootable ? tr("Bootable floppy image")
                                            : tr("Floppy image"));
    } else if (info.track_count > 0) {
        m_tracks->setText(tr("Media: %1 track(s)").arg(info.track_count));
        m_tracks->setToolTip(QString());
        m_boot->setText(info.is_bootable ? tr("El Torito")
                                          : tr("No boot"));
        m_boot->setToolTip(info.is_bootable ? tr("El Torito bootable image")
                                            : tr("Not bootable"));
    } else {
        m_tracks->setText(tr("Media: -"));
        m_tracks->setToolTip(QString());
        m_boot->setText(info.is_bootable ? tr("El Torito")
                                          : tr("No boot"));
        m_boot->setToolTip(info.is_bootable ? tr("El Torito bootable image")
                                            : tr("Not bootable"));
    }

    if (info.is_bootable != 0) {
        m_boot->setStyleSheet(QStringLiteral(
            "QLabel { background: #d9f2d9; color: #1e5b1e; border: 1px solid "
            "#86c986; border-radius: 4px; padding: 3px 8px; font-weight: "
            "bold; }"));
    } else {
        m_boot->setStyleSheet(QStringLiteral(
            "QLabel { background: #eeeeee; color: #555555; border: 1px solid "
            "#cccccc; border-radius: 4px; padding: 3px 8px; }"));
    }

    const uint32_t capabilities = minda_format_capabilities(info.format);
    QStringList caps;
    if ((capabilities & MINDA_CAP_READ) != 0) {
        caps << tr("Read");
    }
    const bool gpl = gplModulesEnabled();
    if ((capabilities & MINDA_CAP_CONVERT) != 0 && gpl &&
        info.format != MINDA_FORMAT_ISO &&
        info.format != MINDA_FORMAT_FLOPPY) {
        caps << tr("Convert");
    }
    if ((capabilities & MINDA_CAP_EXTRACT) != 0) {
        caps << tr("Extract");
    }
    if ((capabilities & MINDA_CAP_WRITE) != 0 &&
        (info.format == MINDA_FORMAT_FLOPPY || gpl)) {
        caps << tr("Write");
    }
    if ((capabilities & MINDA_CAP_EDIT) != 0 &&
        (info.format == MINDA_FORMAT_FLOPPY || gpl)) {
        caps << tr("Edit");
    }
    const QString capsText = caps.isEmpty() ? QStringLiteral("-")
                                            : caps.join(QStringLiteral(", "));
    setToolTip(tr("%1\nCapabilities: %2").arg(path, capsText));
}
