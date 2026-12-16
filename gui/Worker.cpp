// Worker.cpp - background jobs for the MindaISO GUI.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Worker.h"

#include <QFile>
#include <QFileInfo>

#include <utility>

Worker::Worker(JobType type, JobConfig config, QObject *parent)
    : QObject(parent), m_type(type), m_config(std::move(config))
{
}

void Worker::cancel()
{
    m_cancelled.store(true, std::memory_order_relaxed);
}

int Worker::progressCallback(const minda_progress_t *progress, void *user)
{
    auto *worker = static_cast<Worker *>(user);
    if (worker == nullptr || progress == nullptr) {
        return 1;
    }
    if (worker->m_cancelled.load(std::memory_order_relaxed)) {
        return 1;
    }

    int percent = -1;
    if (progress->total > 0) {
        const double ratio = static_cast<double>(progress->processed) /
                             static_cast<double>(progress->total);
        percent = static_cast<int>(ratio * 100.0);
        if (percent < 0) {
            percent = 0;
        } else if (percent > 100) {
            percent = 100;
        }
    }
    const QString message =
        progress->message != nullptr
            ? QString::fromUtf8(progress->message)
            : QString::fromLatin1(minda_progress_stage_name(progress->stage));
    emit worker->progress(percent, message);
    return 0;
}

minda_status_t Worker::entryCallback(const minda_entry_t *entry, void *user)
{
    auto *worker = static_cast<Worker *>(user);
    if (worker == nullptr || entry == nullptr) {
        return MINDA_E_INVALID_ARG;
    }
    if (worker->m_cancelled.load(std::memory_order_relaxed)) {
        return MINDA_E_CANCELLED;
    }
    ImageEntry item;
    item.path = QString::fromUtf8(entry->path);
    item.size = entry->size;
    item.mtime = entry->mtime_unix;
    item.flags = entry->flags;
    worker->m_result.entries.append(item);
    return MINDA_OK;
}

void Worker::fail(minda_status_t status, const minda_error_t &err)
{
    m_result.status = static_cast<int>(status);
    const QString context = QString::fromUtf8(err.context);
    const QString message = QString::fromUtf8(err.message);
    m_result.error = context.isEmpty() ? message
                                      : QStringLiteral("%1: %2").arg(context,
                                                                     message);
    if (m_result.error.isEmpty()) {
        m_result.error = QString::fromLatin1(minda_status_string(status));
    }
}

bool Worker::loadImage(const QString &path)
{
    m_result.path = path;
    m_result.info = minda_image_info_t{};
    m_result.entries.clear();
    m_result.error.clear();
    m_result.status = static_cast<int>(MINDA_OK);

    const QByteArray pathBytes = path.toUtf8();
    minda_error_t err;
    minda_error_clear(&err);

    minda_open_options_t openOptions = minda_open_options_default();
    openOptions.progress = &Worker::progressCallback;
    openOptions.progress_user = this;

    minda_image_t *image = nullptr;
    minda_status_t st = minda_image_open(pathBytes.constData(), &openOptions,
                                         &image, &err);
    if (st != MINDA_OK) {
        fail(st, err);
        return false;
    }

    st = minda_image_get_info(image, &m_result.info, &err);
    if (st != MINDA_OK) {
        (void)minda_image_close(image);
        fail(st, err);
        return false;
    }

    minda_list_options_t listOptions = minda_list_options_default();
    listOptions.recursive = 1;
    st = minda_image_list(image, &listOptions, &Worker::entryCallback, this,
                          &err);
    (void)minda_image_close(image);
    if (st != MINDA_OK) {
        fail(st, err);
        return false;
    }
    return true;
}

void Worker::run()
{
    m_result.type = m_type;
    m_result.message.clear();
    m_result.error.clear();
    m_result.bootSector.clear();

    minda_error_t err;
    minda_error_clear(&err);
    minda_status_t st = MINDA_OK;

    switch (m_type) {
    case JobType::OpenImage:
        if (loadImage(m_config.imagePath)) {
            m_result.message = tr("Image opened");
        }
        break;

    case JobType::AddPaths: {
        minda_edit_options_t options = minda_edit_options_default();
        options.overwrite_existing_entry = m_config.overwrite ? 1 : 0;
        options.create_parents = 1;
        options.progress = &Worker::progressCallback;
        options.progress_user = this;

        QString destDir = m_config.destDir;
        if (destDir.isEmpty()) {
            destDir = QStringLiteral("/");
        }
        if (!destDir.startsWith(QLatin1Char('/'))) {
            destDir.prepend(QLatin1Char('/'));
        }
        if (!destDir.endsWith(QLatin1Char('/'))) {
            destDir.append(QLatin1Char('/'));
        }

        for (const QString &hostPath : m_config.hostPaths) {
            if (m_cancelled.load(std::memory_order_relaxed)) {
                m_result.status = static_cast<int>(MINDA_E_CANCELLED);
                m_result.error = tr("Cancelled");
                break;
            }
            const QFileInfo info(hostPath);
            if (info.fileName().isEmpty()) {
                m_result.status = static_cast<int>(MINDA_E_INVALID_ARG);
                m_result.error = tr("Invalid host path: %1").arg(hostPath);
                break;
            }
            const QString destPath = destDir + info.fileName();
            st = minda_add_file(m_config.imagePath.toUtf8().constData(),
                                hostPath.toUtf8().constData(),
                                destPath.toUtf8().constData(), &options, &err);
            if (st != MINDA_OK) {
                fail(st, err);
                break;
            }
        }
        if (st == MINDA_OK && m_result.status == static_cast<int>(MINDA_OK)) {
            if (loadImage(m_config.imagePath)) {
                m_result.message = tr("Added %1 item(s)")
                                       .arg(m_config.hostPaths.size());
            }
        }
        break;
    }

    case JobType::RemovePaths: {
        minda_edit_options_t options = minda_edit_options_default();
        options.progress = &Worker::progressCallback;
        options.progress_user = this;

        for (const QString &imagePath : m_config.imagePaths) {
            if (m_cancelled.load(std::memory_order_relaxed)) {
                m_result.status = static_cast<int>(MINDA_E_CANCELLED);
                m_result.error = tr("Cancelled");
                break;
            }
            st = minda_remove_file(m_config.imagePath.toUtf8().constData(),
                                   imagePath.toUtf8().constData(), &options,
                                   &err);
            if (st != MINDA_OK) {
                fail(st, err);
                break;
            }
        }
        if (st == MINDA_OK && m_result.status == static_cast<int>(MINDA_OK)) {
            if (loadImage(m_config.imagePath)) {
                m_result.message = tr("Removed %1 item(s)")
                                       .arg(m_config.imagePaths.size());
            }
        }
        break;
    }

    case JobType::ExtractAll: {
        minda_extract_options_t options = minda_extract_options_default();
        options.overwrite = 1;
        options.progress = &Worker::progressCallback;
        options.progress_user = this;
        st = minda_extract_image(m_config.imagePath.toUtf8().constData(),
                                 m_config.destDir.toUtf8().constData(),
                                 &options, &err);
        if (st != MINDA_OK) {
            fail(st, err);
        } else {
            m_result.path = m_config.destDir;
            m_result.message =
                tr("Extracted to %1").arg(m_config.destDir);
        }
        break;
    }

    case JobType::ExtractPaths: {
        minda_extract_options_t options = minda_extract_options_default();
        options.overwrite = 1;
        options.progress = &Worker::progressCallback;
        options.progress_user = this;
        int extracted = 0;
        for (const QString &imagePath : m_config.imagePaths) {
            if (m_cancelled.load(std::memory_order_relaxed)) {
                m_result.status = static_cast<int>(MINDA_E_CANCELLED);
                m_result.error = tr("Cancelled");
                break;
            }
            const QByteArray filter = imagePath.toUtf8();
            options.path_filter = filter.constData();
            st = minda_extract_image(m_config.imagePath.toUtf8().constData(),
                                     m_config.destDir.toUtf8().constData(),
                                     &options, &err);
            if (st != MINDA_OK) {
                fail(st, err);
                break;
            }
            ++extracted;
        }
        if (st == MINDA_OK &&
            m_result.status == static_cast<int>(MINDA_OK)) {
            m_result.path = m_config.destDir;
            m_result.message =
                tr("Extracted %1 item(s) to %2")
                    .arg(extracted)
                    .arg(m_config.destDir);
        }
        break;
    }

    case JobType::ConvertToIso: {
        minda_convert_options_t options = minda_convert_options_default();
        options.overwrite = m_config.overwrite ? 1 : 0;
        options.progress = &Worker::progressCallback;
        options.progress_user = this;
        st = minda_convert_to_iso(m_config.imagePath.toUtf8().constData(),
                                  m_config.outputPath.toUtf8().constData(),
                                  &options, &err);
        if (st != MINDA_OK) {
            fail(st, err);
        } else {
            m_result.path = m_config.outputPath;
            m_result.message =
                tr("Converted to %1").arg(m_config.outputPath);
        }
        break;
    }

    case JobType::CreateFloppy: {
        minda_create_floppy_options_t options =
            minda_create_floppy_options_default();
        options.size =
            static_cast<minda_floppy_size_t>(m_config.floppySize);
        options.fat_bits = m_config.fatBits;
        QByteArray label = m_config.label.toUtf8();
        QByteArray oem = m_config.oem.toUtf8();
        options.volume_label = label.isEmpty() ? nullptr : label.constData();
        options.oem_name = oem.isEmpty() ? nullptr : oem.constData();
        options.overwrite = m_config.overwrite ? 1 : 0;
        options.progress = &Worker::progressCallback;
        options.progress_user = this;
        st = minda_create_floppy(m_config.outputPath.toUtf8().constData(),
                                 &options, &err);
        if (st != MINDA_OK) {
            fail(st, err);
        } else if (loadImage(m_config.outputPath)) {
            m_result.message =
                tr("Created %1").arg(m_config.outputPath);
        }
        break;
    }

    case JobType::ReadBootSector: {
        unsigned char sector[MINDA_BOOT_SECTOR_SIZE];
        st = minda_read_boot_sector(m_config.imagePath.toUtf8().constData(),
                                    sector, &err);
        if (st != MINDA_OK) {
            fail(st, err);
        } else {
            m_result.bootSector =
                QByteArray(reinterpret_cast<const char *>(sector),
                           static_cast<qsizetype>(MINDA_BOOT_SECTOR_SIZE));
        }
        break;
    }

    case JobType::WriteBootSector: {
        QFile file(m_config.bootFile);
        if (!file.open(QIODevice::ReadOnly)) {
            m_result.status = static_cast<int>(MINDA_E_IO);
            m_result.error =
                tr("Cannot open boot sector file '%1'").arg(m_config.bootFile);
            break;
        }
        const QByteArray data = file.readAll();
        if (data.size() != static_cast<qsizetype>(MINDA_BOOT_SECTOR_SIZE)) {
            m_result.status = static_cast<int>(MINDA_E_INVALID_ARG);
            m_result.error =
                tr("Boot sector file must be exactly %1 bytes")
                    .arg(MINDA_BOOT_SECTOR_SIZE);
            break;
        }
        minda_boot_sector_options_t options =
            minda_boot_sector_options_default();
        options.preserve_bpb = m_config.preserveBpb ? 1 : 0;
        st = minda_write_boot_sector(
            m_config.imagePath.toUtf8().constData(),
            reinterpret_cast<const unsigned char *>(data.constData()), &options,
            &err);
        if (st != MINDA_OK) {
            fail(st, err);
        } else if (loadImage(m_config.imagePath)) {
            m_result.message = tr("Boot sector injected");
        }
        break;
    }
    }

    emit finished(m_result);
}
