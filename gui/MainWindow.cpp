// MainWindow.cpp - MindaISO-GUI main window.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MainWindow.h"

#include "BootSectorDialog.h"
#include "FloppyDialog.h"
#include "ImageTreeView.h"
#include "InfoPanel.h"
#include "LocalStorageView.h"
#include "UiUtils.h"

#include <QAction>
#include <QApplication>
#include <QBrush>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHash>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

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

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("MindaISO"));
    resize(1000, 680);
    setAcceptDrops(true);

    setupActions();
    setupMenus();
    setupToolBar();
    setupCentral();
    updateActions();
}

MainWindow::~MainWindow() = default;

void MainWindow::setupActions()
{
    m_openAction = new QAction(
        style()->standardIcon(QStyle::SP_DialogOpenButton),
        tr("&Open Image..."), this);
    m_openAction->setShortcut(QKeySequence::Open);

    m_createFloppyAction = new QAction(
        style()->standardIcon(QStyle::SP_DriveFDIcon),
        tr("Create &Floppy..."), this);
    m_createFloppyAction->setShortcut(
        QKeySequence(QStringLiteral("Ctrl+N")));

    m_convertAction = new QAction(
        style()->standardIcon(QStyle::SP_DialogSaveButton),
        tr("Convert to &ISO..."), this);
    m_convertAction->setShortcut(
        QKeySequence(QStringLiteral("Ctrl+Shift+C")));

    m_extractAction = new QAction(
        style()->standardIcon(QStyle::SP_DirOpenIcon),
        tr("&Extract All..."), this);
    m_extractAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));

    m_addFilesAction = new QAction(
        style()->standardIcon(QStyle::SP_FileIcon), tr("&Add Files..."), this);
    m_addFilesAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));

    m_addFolderAction = new QAction(
        style()->standardIcon(QStyle::SP_FileDialogNewFolder),
        tr("Add F&older..."), this);

    m_removeAction = new QAction(
        style()->standardIcon(QStyle::SP_TrashIcon),
        tr("&Remove Selected"), this);
    m_removeAction->setShortcut(QKeySequence::Delete);

    m_bootAction = new QAction(
        style()->standardIcon(QStyle::SP_ComputerIcon),
        tr("&Boot Sector Tools..."), this);
    m_bootAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+B")));

    m_refreshAction = new QAction(
        style()->standardIcon(QStyle::SP_BrowserReload), tr("&Refresh"), this);
    m_refreshAction->setShortcut(QKeySequence::Refresh);

    m_dualPaneAction = new QAction(tr("&Dual-Pane (UltraISO Style)"), this);
    m_dualPaneAction->setCheckable(true);
    m_dualPaneAction->setChecked(true);
    m_dualPaneAction->setShortcut(QKeySequence(QStringLiteral("F9")));

    m_exitAction = new QAction(
        style()->standardIcon(QStyle::SP_DialogCloseButton), tr("E&xit"),
        this);
    m_exitAction->setShortcut(QKeySequence::Quit);

    m_aboutAction = new QAction(
        style()->standardIcon(QStyle::SP_MessageBoxInformation),
        tr("&About MindaISO"), this);

    connect(m_openAction, &QAction::triggered, this, &MainWindow::openImage);
    connect(m_createFloppyAction, &QAction::triggered, this,
            &MainWindow::createFloppy);
    connect(m_convertAction, &QAction::triggered, this,
            &MainWindow::convertToIso);
    connect(m_extractAction, &QAction::triggered, this,
            &MainWindow::extractAll);
    connect(m_addFilesAction, &QAction::triggered, this,
            &MainWindow::addFiles);
    connect(m_addFolderAction, &QAction::triggered, this,
            &MainWindow::addFolder);
    connect(m_removeAction, &QAction::triggered, this,
            &MainWindow::removeSelected);
    connect(m_bootAction, &QAction::triggered, this,
            &MainWindow::bootSectorTools);
    connect(m_refreshAction, &QAction::triggered, this,
            &MainWindow::refreshImage);
    connect(m_dualPaneAction, &QAction::toggled, this,
            &MainWindow::toggleDualPane);
    connect(m_exitAction, &QAction::triggered, this, &QWidget::close);
    connect(m_aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
}

void MainWindow::setupMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(m_openAction);
    fileMenu->addAction(m_createFloppyAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_convertAction);
    fileMenu->addAction(m_extractAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_addFilesAction);
    fileMenu->addAction(m_addFolderAction);
    fileMenu->addAction(m_removeAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_exitAction);

    QMenu *viewMenu = menuBar()->addMenu(tr("&View"));
    viewMenu->addAction(m_dualPaneAction);

    QMenu *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(m_bootAction);
    toolsMenu->addAction(m_refreshAction);

    QMenu *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(m_aboutAction);
}

void MainWindow::setupToolBar()
{
    auto *toolbar = addToolBar(tr("Main"));
    toolbar->setObjectName(QStringLiteral("MainToolBar"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(m_openAction);
    toolbar->addAction(m_createFloppyAction);
    toolbar->addSeparator();
    toolbar->addAction(m_convertAction);
    toolbar->addAction(m_extractAction);
    toolbar->addSeparator();
    toolbar->addAction(m_addFilesAction);
    toolbar->addAction(m_addFolderAction);
    toolbar->addAction(m_removeAction);
    toolbar->addSeparator();
    toolbar->addAction(m_bootAction);
    toolbar->addAction(m_refreshAction);
    toolbar->addSeparator();
    toolbar->addAction(m_aboutAction);
}

void MainWindow::setupCentral()
{
    m_splitter = new QSplitter(Qt::Horizontal, this);

    auto *imagePane = new QWidget(m_splitter);
    auto *imageLayout = new QVBoxLayout(imagePane);
    imageLayout->setContentsMargins(0, 0, 0, 0);
    imageLayout->setSpacing(4);

    m_infoPanel = new InfoPanel(imagePane);
    imageLayout->addWidget(m_infoPanel);

    m_tree = new ImageTreeView(imagePane);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    imageLayout->addWidget(m_tree, 1);

    m_localPane = new QWidget(m_splitter);
    auto *localLayout = new QVBoxLayout(m_localPane);
    localLayout->setContentsMargins(0, 0, 0, 0);
    localLayout->setSpacing(4);

    auto *localHeader = new QHBoxLayout();
    auto *localTitle = new QLabel(tr("Local Storage"), m_localPane);
    localTitle->setStyleSheet(QStringLiteral("font-weight: bold;"));

    auto *upButton = new QToolButton(m_localPane);
    upButton->setIcon(style()->standardIcon(QStyle::SP_FileDialogToParent));
    upButton->setToolTip(tr("Up one level"));
    upButton->setAutoRaise(true);

    auto *homeButton = new QToolButton(m_localPane);
    homeButton->setIcon(style()->standardIcon(QStyle::SP_DirHomeIcon));
    homeButton->setToolTip(tr("Home"));
    homeButton->setAutoRaise(true);

    m_localPathEdit = new QLineEdit(m_localPane);
    m_localPathEdit->setClearButtonEnabled(true);
    localHeader->addWidget(localTitle);
    localHeader->addWidget(upButton);
    localHeader->addWidget(homeButton);
    localHeader->addWidget(m_localPathEdit, 1);
    localLayout->addLayout(localHeader);

    m_localModel = new QFileSystemModel(this);
    m_localModel->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot |
                            QDir::AllDirs);
#if defined(Q_OS_WIN)
    m_localModel->setRootPath(QString());
#else
    m_localModel->setRootPath(QDir::rootPath());
#endif

    m_localView = new LocalStorageView(m_localPane);
    m_localView->setModel(m_localModel);
    m_localView->setColumnWidth(0, 260);
    m_localView->setColumnWidth(1, 90);
    m_localView->setColumnHidden(2, true);
    m_localView->setColumnWidth(3, 150);
    m_localView->sortByColumn(0, Qt::AscendingOrder);
    localLayout->addWidget(m_localView, 1);

    setLocalPath(QDir::homePath());

    m_splitter->addWidget(imagePane);
    m_splitter->addWidget(m_localPane);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({560, 440});
    setCentralWidget(m_splitter);

    connect(m_tree, &QTreeWidget::itemDoubleClicked, this,
            &MainWindow::onItemDoubleClicked);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this,
            &MainWindow::onSelectionChanged);
    connect(m_tree, &ImageTreeView::filesDropped, this,
            &MainWindow::onFilesDropped);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this,
            &MainWindow::showContextMenu);
    connect(m_localView, &QTreeView::doubleClicked, this,
            &MainWindow::onLocalDoubleClicked);
    connect(m_localView, &LocalStorageView::imagePathsDropped, this,
            &MainWindow::onImagePathsDroppedToLocal);
    connect(m_localPathEdit, &QLineEdit::returnPressed, this, [this]() {
        setLocalPath(m_localPathEdit->text());
    });
    connect(upButton, &QToolButton::clicked, this, [this]() {
        QDir dir(m_currentLocalPath);
        if (dir.cdUp()) {
            setLocalPath(dir.absolutePath());
        }
    });
    connect(homeButton, &QToolButton::clicked, this, [this]() {
        setLocalPath(QDir::homePath());
    });

    statusBar()->showMessage(tr("Ready"));
}
void MainWindow::updateActions()
{
    const bool hasImage = m_hasImage;
    const uint32_t capabilities =
        hasImage ? minda_format_capabilities(m_info.format) : 0u;
    const bool gpl = gplModulesEnabled();
    const bool canEdit =
        hasImage &&
        (capabilities & static_cast<uint32_t>(MINDA_CAP_EDIT)) != 0 &&
        (m_info.format == MINDA_FORMAT_FLOPPY || gpl);
    const bool canConvert =
        hasImage &&
        (capabilities & static_cast<uint32_t>(MINDA_CAP_CONVERT)) != 0 &&
        (m_info.format == MINDA_FORMAT_ISO || gpl);
    const bool canExtract =
        hasImage &&
        (capabilities & static_cast<uint32_t>(MINDA_CAP_READ)) != 0 &&
        (m_info.format == MINDA_FORMAT_ISO ||
         m_info.format == MINDA_FORMAT_FLOPPY || gpl);

    m_convertAction->setEnabled(canConvert);
    m_extractAction->setEnabled(canExtract);
    m_addFilesAction->setEnabled(canEdit);
    m_addFolderAction->setEnabled(canEdit);
    m_removeAction->setEnabled(canEdit && !m_tree->selectedItems().isEmpty());
    m_bootAction->setEnabled(hasImage);
    m_refreshAction->setEnabled(hasImage);
}

void MainWindow::setImage(const JobResult &result)
{
    if (result.path.isEmpty()) {
        return;
    }
    m_imagePath = result.path;
    m_info = result.info;
    m_hasImage = true;
    m_infoPanel->setInfo(m_imagePath, m_info);
    buildTree(result.entries);
    setWindowTitle(QStringLiteral("MindaISO - %1")
                       .arg(QFileInfo(m_imagePath).fileName()));
    if (!result.message.isEmpty()) {
        statusBar()->showMessage(result.message, 6000);
    } else {
        statusBar()->showMessage(
            tr("%1 entries").arg(result.entries.size()),
            6000);
    }
    updateActions();
}

void MainWindow::buildTree(const QVector<ImageEntry> &entries)
{
    m_tree->setSortingEnabled(false);
    m_tree->clear();

    auto *root = new QTreeWidgetItem(m_tree);
    root->setText(0, QStringLiteral("/"));
    root->setData(0, ImageTreeView::PathRole, QStringLiteral("/"));
    root->setData(0, ImageTreeView::DirRole, true);
    root->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
    root->setExpanded(true);

    QHash<QString, QTreeWidgetItem *> dirs;
    dirs.insert(QString(), root);

    for (const ImageEntry &entry : entries) {
        QString path = entry.path;
        while (path.startsWith(QLatin1Char('/'))) {
            path.remove(0, 1);
        }
        if (path.isEmpty()) {
            continue;
        }
        const QStringList parts = path.split(QLatin1Char('/'),
                                             Qt::SkipEmptyParts);
        if (parts.isEmpty()) {
            continue;
        }
        const bool isDir = (entry.flags & MINDA_ENTRY_DIR) != 0;
        QTreeWidgetItem *parent = root;
        QString key;
        for (int i = 0; i < parts.size(); ++i) {
            key = key.isEmpty()
                      ? parts.at(i)
                      : key + QLatin1Char('/') + parts.at(i);
            const bool last = (i == parts.size() - 1);
            QTreeWidgetItem *item = dirs.value(key, nullptr);
            if (item == nullptr) {
                item = new QTreeWidgetItem(parent);
                item->setText(0, parts.at(i));
                item->setData(0, ImageTreeView::PathRole, key);
                const bool itemIsDir = !last || isDir;
                item->setData(0, ImageTreeView::DirRole, itemIsDir);
                item->setIcon(
                    0, style()->standardIcon(itemIsDir ? QStyle::SP_DirIcon
                                                       : QStyle::SP_FileIcon));
                if (itemIsDir) {
                    dirs.insert(key, item);
                }
            }
            if (last) {
                item->setData(0, ImageTreeView::DirRole, isDir);
                item->setText(1, isDir ? QString() : mindaHumanSize(entry.size));
                item->setText(2, mindaFormatTimestamp(entry.mtime));
                item->setText(3, isDir ? tr("Folder") : tr("File"));
                item->setIcon(
                    0, style()->standardIcon(isDir ? QStyle::SP_DirIcon
                                                   : QStyle::SP_FileIcon));
                if ((entry.flags & MINDA_ENTRY_HIDDEN) != 0) {
                    item->setForeground(0, QBrush(Qt::gray));
                }
            }
            parent = item;
        }
    }

    m_tree->setSortingEnabled(true);
    m_tree->sortItems(0, Qt::AscendingOrder);
    root->setExpanded(true);
}

QString MainWindow::selectedDestinationDir() const
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (item == nullptr) {
        return QStringLiteral("/");
    }
    const QString path = item->data(0, ImageTreeView::PathRole).toString();
    if (path.isEmpty() || path == QStringLiteral("/")) {
        return QStringLiteral("/");
    }
    if (item->data(0, ImageTreeView::DirRole).toBool()) {
        return QStringLiteral("/") + path;
    }
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QStringLiteral("/")
                     : QStringLiteral("/") + path.left(static_cast<int>(slash));
}

QStringList MainWindow::selectedImagePaths() const
{
    QStringList paths;
    for (QTreeWidgetItem *item : m_tree->selectedItems()) {
        const QString path = item->data(0, ImageTreeView::PathRole).toString();
        if (path.isEmpty() || path == QStringLiteral("/")) {
            continue;
        }
        paths << path;
    }
    std::sort(paths.begin(), paths.end(),
              [](const QString &a, const QString &b) {
                  if (a.size() != b.size()) {
                      return a.size() < b.size();
                  }
                  return a < b;
              });

    QStringList result;
    for (const QString &path : paths) {
        bool covered = false;
        for (const QString &selected : result) {
            if (path == selected ||
                path.startsWith(selected + QLatin1Char('/'))) {
                covered = true;
                break;
            }
        }
        if (!covered) {
            result << path;
        }
    }
    return result;
}

void MainWindow::setLocalPath(const QString &path)
{
    if (m_localModel == nullptr || m_localView == nullptr) {
        return;
    }
    QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
    if (clean.isEmpty()) {
        return;
    }
    if (QDir::isRelativePath(clean)) {
        clean = QDir::current().absoluteFilePath(clean);
        clean = QDir::cleanPath(clean);
    }
    const QFileInfo info(clean);
    if (!info.exists() || !info.isDir()) {
        statusBar()->showMessage(tr("Not a directory: %1").arg(path), 4000);
        if (m_localPathEdit != nullptr) {
            m_localPathEdit->setText(
                QDir::toNativeSeparators(m_currentLocalPath));
        }
        return;
    }
    const QModelIndex index = m_localModel->index(clean);
    if (!index.isValid()) {
        statusBar()->showMessage(tr("Cannot open directory: %1").arg(clean),
                                 4000);
        return;
    }
    m_currentLocalPath = clean;
    if (m_localPathEdit != nullptr) {
        m_localPathEdit->setText(QDir::toNativeSeparators(clean));
    }
    m_localView->setRootIndex(index);
}

void MainWindow::onLocalDoubleClicked(const QModelIndex &index)
{
    if (!index.isValid() || m_localModel == nullptr) {
        return;
    }
    const QString path = m_localModel->filePath(index);
    if (QFileInfo(path).isDir()) {
        setLocalPath(path);
    }
}

void MainWindow::onImagePathsDroppedToLocal(const QStringList &paths,
                                            const QString &targetDir)
{
    if (!m_hasImage || paths.isEmpty()) {
        return;
    }
    QString target = targetDir;
    if (target.isEmpty()) {
        target = m_currentLocalPath;
    }
    if (target.isEmpty()) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.destDir = target;
    config.imagePaths = paths;
    startJob(JobType::ExtractPaths, config,
             tr("Extracting %1 item(s)...").arg(paths.size()), true);
}

void MainWindow::toggleDualPane(bool enabled)
{
    if (m_localPane != nullptr) {
        m_localPane->setVisible(enabled);
    }
    if (enabled && m_splitter != nullptr) {
        m_splitter->setSizes({560, 440});
    }
}

bool MainWindow::editable() const
{
    return m_hasImage &&
           (minda_format_capabilities(m_info.format) &
            static_cast<uint32_t>(MINDA_CAP_EDIT)) != 0 &&
           (m_info.format == MINDA_FORMAT_FLOPPY || gplModulesEnabled());
}

bool MainWindow::convertible() const
{
    if (!m_hasImage || m_info.format == MINDA_FORMAT_ISO ||
        m_info.format == MINDA_FORMAT_FLOPPY) {
        return false;
    }
    return (minda_format_capabilities(m_info.format) &
            static_cast<uint32_t>(MINDA_CAP_CONVERT)) != 0 &&
           gplModulesEnabled();
}

void MainWindow::startJob(JobType type, const JobConfig &config,
                          const QString &title, bool showProgress)
{
    if (m_busy) {
        QMessageBox::information(this, tr("MindaISO"),
                                 tr("Another operation is still running."));
        return;
    }
    m_busy = true;

    auto *thread = new QThread(this);
    auto *worker = new Worker(type, config);
    worker->moveToThread(thread);
    m_thread = thread;
    m_worker = worker;

    if (showProgress) {
        m_progress = new QProgressDialog(title, tr("Cancel"), 0, 0, this);
        m_progress->setWindowTitle(tr("MindaISO"));
        m_progress->setWindowModality(Qt::WindowModal);
        m_progress->setMinimumDuration(0);
        m_progress->setAutoClose(false);
        m_progress->setAutoReset(false);
        m_progress->setLabelText(title);
        connect(m_progress, &QProgressDialog::canceled, worker, &Worker::cancel);
        m_progress->show();
    }

    connect(thread, &QThread::started, worker, &Worker::run);
    connect(worker, &Worker::progress, this, &MainWindow::onProgress);
    connect(worker, &Worker::finished, this, &MainWindow::onJobFinished);
    connect(worker, &Worker::finished, thread, &QThread::quit);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, thread]() {
        if (m_thread.data() == thread) {
            m_thread = nullptr;
        }
    });
    statusBar()->showMessage(title);
    thread->start();
}

void MainWindow::onProgress(int percent, const QString &message)
{
    if (m_progress.isNull()) {
        return;
    }
    if (percent < 0) {
        m_progress->setRange(0, 0);
    } else {
        m_progress->setRange(0, 100);
        m_progress->setValue(percent);
    }
    if (!message.isEmpty()) {
        m_progress->setLabelText(message);
    }
}

void MainWindow::onJobFinished(const JobResult &result)
{
    m_busy = false;
    if (!m_progress.isNull()) {
        m_progress->close();
        m_progress->deleteLater();
        m_progress = nullptr;
    }
    m_worker = nullptr;

    if (result.status == static_cast<int>(MINDA_E_CANCELLED)) {
        statusBar()->showMessage(tr("Cancelled"), 5000);
        return;
    }
    if (result.status != static_cast<int>(MINDA_OK)) {
        const QString detail = result.error.isEmpty()
                                   ? QString::fromLatin1(
                                         minda_status_string(
                                             static_cast<minda_status_t>(
                                                 result.status)))
                                   : result.error;
        QMessageBox::critical(this, tr("MindaISO"), detail);
        statusBar()->showMessage(tr("Operation failed"), 5000);
        return;
    }

    switch (result.type) {
    case JobType::OpenImage:
    case JobType::AddPaths:
    case JobType::RemovePaths:
    case JobType::CreateFloppy:
    case JobType::WriteBootSector:
        setImage(result);
        break;
    case JobType::ConvertToIso:
    case JobType::ExtractAll:
    case JobType::ExtractPaths:
        QMessageBox::information(this, tr("MindaISO"), result.message);
        statusBar()->showMessage(result.message, 6000);
        break;
    case JobType::ReadBootSector:
        break;
    }
}

void MainWindow::openImage()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Image"), QFileInfo(m_imagePath).absolutePath(),
        tr("Disc images (*.iso *.bin *.cue *.daa *.uif *.nrg *.mdf *.mds "
           "*.cdi *.img *.ima *.vfd);;All files (*)"));
    openPath(path);
}

void MainWindow::openPath(const QString &path)
{
    if (path.isEmpty()) {
        return;
    }
    JobConfig config;
    config.imagePath = path;
    startJob(JobType::OpenImage, config, tr("Opening image..."), true);
}

void MainWindow::createFloppy()
{
    FloppyDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    JobConfig config;
    config.outputPath = dialog.path();
    config.floppySize = dialog.sizeValue();
    config.fatBits = dialog.fatBits();
    config.label = dialog.label();
    config.oem = dialog.oem();
    config.overwrite = dialog.overwrite();
    startJob(JobType::CreateFloppy, config, tr("Creating floppy image..."),
             true);
}

void MainWindow::convertToIso()
{
    if (!convertible()) {
        return;
    }
    const QFileInfo info(m_imagePath);
    const QString suggested =
        info.absolutePath() + QLatin1Char('/') + info.completeBaseName() +
        QStringLiteral(".iso");
    const QString output = QFileDialog::getSaveFileName(
        this, tr("Convert to ISO"), suggested,
        tr("ISO images (*.iso);;All files (*)"));
    if (output.isEmpty()) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.outputPath = output;
    config.overwrite = true;
    startJob(JobType::ConvertToIso, config, tr("Converting to ISO..."), true);
}

void MainWindow::extractAll()
{
    if (!m_hasImage) {
        return;
    }
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Extract All"), QFileInfo(m_imagePath).absolutePath());
    if (dir.isEmpty()) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.destDir = dir;
    startJob(JobType::ExtractAll, config, tr("Extracting image..."), true);
}

void MainWindow::addFiles()
{
    if (!editable()) {
        QMessageBox::information(
            this, tr("Add Files"),
            tr("This image format does not support editing."));
        return;
    }
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Add Files"), QFileInfo(m_imagePath).absolutePath(),
        tr("All files (*)"));
    if (files.isEmpty()) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.destDir = selectedDestinationDir();
    config.hostPaths = files;
    startJob(JobType::AddPaths, config,
             tr("Adding %1 file(s)...").arg(files.size()), true);
}

void MainWindow::addFolder()
{
    if (!editable()) {
        QMessageBox::information(
            this, tr("Add Folder"),
            tr("This image format does not support editing."));
        return;
    }
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Add Folder"), QFileInfo(m_imagePath).absolutePath());
    if (dir.isEmpty()) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.destDir = selectedDestinationDir();
    config.hostPaths = QStringList{dir};
    startJob(JobType::AddPaths, config, tr("Adding folder..."), true);
}

void MainWindow::removeSelected()
{
    if (!editable()) {
        return;
    }
    const QStringList paths = selectedImagePaths();
    if (paths.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, tr("Remove Selected"),
        tr("Remove %1 selected item(s) from the image?").arg(paths.size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.imagePaths = paths;
    startJob(JobType::RemovePaths, config,
             tr("Removing %1 item(s)...").arg(paths.size()), true);
}

void MainWindow::bootSectorTools()
{
    if (!m_hasImage) {
        return;
    }
    BootSectorDialog dialog(m_imagePath, this);
    connect(&dialog, &BootSectorDialog::bootSectorChanged, this,
            &MainWindow::refreshImage);
    dialog.exec();
}

void MainWindow::refreshImage()
{
    if (!m_hasImage) {
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    startJob(JobType::OpenImage, config, tr("Refreshing image..."), true);
}

void MainWindow::showAbout()
{
    QMessageBox about(this);
    about.setWindowTitle(tr("About MindaISO"));
    about.setIconPixmap(QApplication::windowIcon().pixmap(96, 96));
    about.setTextFormat(Qt::RichText);
    about.setText(
        tr("<h3>MindaISO %1</h3>"
           "<p>Cross-platform disc image Swiss Army knife.</p>"
           "<p><b>Application:</b> GPLv3<br/>"
           "<b>Core library:</b> LGPLv3<br/>"
           "<b>Qt:</b> %2</p>"
           "<p>ISO 9660, BIN/CUE, DAA, UIF, NRG, MDF, CDI, floppy/FAT, "
           "El Torito.</p>")
            .arg(QString::fromLatin1(minda_version_string()),
                 QString::fromLatin1(qVersion())));
    about.setStandardButtons(QMessageBox::Ok);
    about.exec();
}

void MainWindow::onFilesDropped(const QStringList &paths)
{
    if (paths.isEmpty()) {
        return;
    }
    if (!m_hasImage) {
        if (paths.size() == 1) {
            JobConfig config;
            config.imagePath = paths.first();
            startJob(JobType::OpenImage, config, tr("Opening image..."), true);
        } else {
            QMessageBox::information(
                this, tr("MindaISO"),
                tr("Open an image first, then drop files onto it."));
        }
        return;
    }
    if (!editable()) {
        QMessageBox::information(
            this, tr("MindaISO"),
            tr("This image format does not support editing."));
        return;
    }
    JobConfig config;
    config.imagePath = m_imagePath;
    config.destDir = selectedDestinationDir();
    config.hostPaths = paths;
    startJob(JobType::AddPaths, config,
             tr("Adding %1 item(s)...").arg(paths.size()), true);
}

void MainWindow::onSelectionChanged()
{
    updateActions();
}

void MainWindow::onItemDoubleClicked(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (item == nullptr) {
        return;
    }
    QString path = item->data(0, ImageTreeView::PathRole).toString();
    if (path == QStringLiteral("/")) {
        path.clear();
    }
    if (item->data(0, ImageTreeView::DirRole).toBool()) {
        item->setExpanded(!item->isExpanded());
        m_tree->scrollToItem(item);
        statusBar()->showMessage(tr("Directory: /%1").arg(path), 4000);
    } else {
        statusBar()->showMessage(
            tr("File: /%1 (%2)").arg(path, item->text(1)), 4000);
    }
}

void MainWindow::showContextMenu(const QPoint &pos)
{
    QMenu menu(this);
    menu.addAction(m_openAction);
    menu.addSeparator();
    menu.addAction(m_addFilesAction);
    menu.addAction(m_addFolderAction);
    menu.addAction(m_removeAction);
    menu.addSeparator();
    menu.addAction(m_extractAction);
    menu.addAction(m_convertAction);
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!m_worker.isNull()) {
        m_worker->cancel();
    }
    if (!m_thread.isNull()) {
        m_thread->quit();
        (void)m_thread->wait(5000);
    }
    QMainWindow::closeEvent(event);
}
