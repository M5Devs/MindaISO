// Worker.h - background jobs for the MindaISO GUI.
//
// All potentially slow libmindaiso calls run on a QThread. The worker owns a
// JobConfig, publishes progress through the C callback, and returns a JobResult
// to the UI thread. Cancellation is cooperative: the progress callback returns
// non-zero once cancel() has been requested.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mindaiso.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>

enum class JobType {
    OpenImage,
    AddPaths,
    RemovePaths,
    ExtractAll,
    ExtractPaths,
    ConvertToIso,
    CreateFloppy,
    ReadBootSector,
    WriteBootSector
};

struct ImageEntry {
    QString path;
    quint64 size = 0;
    qint64 mtime = 0;
    quint32 flags = 0;
};

struct JobConfig {
    QString imagePath;
    QString outputPath;
    QString destDir;
    QStringList hostPaths;
    QStringList imagePaths;
    QString bootFile;
    int floppySize = MINDA_FLOPPY_1440K;
    int fatBits = 0;
    QString label;
    QString oem;
    bool overwrite = false;
    bool preserveBpb = true;
};

struct JobResult {
    JobType type = JobType::OpenImage;
    int status = 0;
    QString error;
    QString path;
    QString message;
    QByteArray bootSector;
    minda_image_info_t info{};
    QVector<ImageEntry> entries;
};

Q_DECLARE_METATYPE(JobResult)

class Worker : public QObject {
    Q_OBJECT
public:
    Worker(JobType type, JobConfig config, QObject *parent = nullptr);

    void cancel();

public slots:
    void run();

signals:
    void progress(int percent, const QString &message);
    void finished(const JobResult &result);

private:
    static int progressCallback(const minda_progress_t *progress, void *user);
    static minda_status_t entryCallback(const minda_entry_t *entry, void *user);

    bool loadImage(const QString &path);
    void fail(minda_status_t status, const minda_error_t &err);

    JobType m_type;
    JobConfig m_config;
    JobResult m_result;
    std::atomic<bool> m_cancelled{false};
};
