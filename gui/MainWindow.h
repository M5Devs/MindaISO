// MainWindow.h - MindaISO-GUI main window.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Worker.h"
#include "mindaiso.h"

#include <QMainWindow>
#include <QPointer>
#include <QPoint>
#include <QStringList>

class QAction;
class QCloseEvent;
class QFileSystemModel;
class QLineEdit;
class QModelIndex;
class QProgressDialog;
class QSplitter;
class QThread;
class QTreeWidgetItem;
class QWidget;
class InfoPanel;
class ImageTreeView;
class LocalStorageView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

public slots:
    void openPath(const QString &path);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void openImage();
    void createFloppy();
    void convertToIso();
    void extractAll();
    void addFiles();
    void addFolder();
    void removeSelected();
    void bootSectorTools();
    void refreshImage();
    void showAbout();

    void onJobFinished(const JobResult &result);
    void onProgress(int percent, const QString &message);
    void onFilesDropped(const QStringList &paths);
    void onImagePathsDroppedToLocal(const QStringList &paths,
                                    const QString &targetDir);
    void onSelectionChanged();
    void onItemDoubleClicked(QTreeWidgetItem *item, int column);
    void onLocalDoubleClicked(const QModelIndex &index);
    void toggleDualPane(bool enabled);
    void showContextMenu(const QPoint &pos);

private:
    void setupActions();
    void setupMenus();
    void setupToolBar();
    void setupCentral();
    void updateActions();
    void setImage(const JobResult &result);
    void buildTree(const QVector<ImageEntry> &entries);
    void startJob(JobType type, const JobConfig &config, const QString &title,
                  bool showProgress);
    void setLocalPath(const QString &path);
    QString selectedDestinationDir() const;
    QStringList selectedImagePaths() const;
    bool editable() const;
    bool convertible() const;

    QSplitter *m_splitter = nullptr;
    InfoPanel *m_infoPanel = nullptr;
    ImageTreeView *m_tree = nullptr;
    QWidget *m_localPane = nullptr;
    QLineEdit *m_localPathEdit = nullptr;
    QFileSystemModel *m_localModel = nullptr;
    LocalStorageView *m_localView = nullptr;
    QString m_currentLocalPath;

    QAction *m_openAction = nullptr;
    QAction *m_createFloppyAction = nullptr;
    QAction *m_convertAction = nullptr;
    QAction *m_extractAction = nullptr;
    QAction *m_addFilesAction = nullptr;
    QAction *m_addFolderAction = nullptr;
    QAction *m_removeAction = nullptr;
    QAction *m_bootAction = nullptr;
    QAction *m_refreshAction = nullptr;
    QAction *m_dualPaneAction = nullptr;
    QAction *m_exitAction = nullptr;
    QAction *m_aboutAction = nullptr;

    QString m_imagePath;
    minda_image_info_t m_info{};
    bool m_hasImage = false;
    bool m_busy = false;

    QPointer<Worker> m_worker;
    QPointer<QThread> m_thread;
    QPointer<QProgressDialog> m_progress;
};
