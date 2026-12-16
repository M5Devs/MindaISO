// LocalStorageView.cpp - local filesystem browser that accepts image-path drops.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LocalStorageView.h"

#include "MimeTypes.h"

#include <QDataStream>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QIODevice>
#include <QMimeData>
#include <QModelIndex>

LocalStorageView::LocalStorageView(QWidget *parent) : QTreeView(parent)
{
    setAcceptDrops(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setUniformRowHeights(true);
    setAlternatingRowColors(true);
    setRootIsDecorated(true);
    setSortingEnabled(true);
    setDropIndicatorShown(true);
}

void LocalStorageView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(
            QString::fromLatin1(mindaiso_gui::ImagePathsMime))) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void LocalStorageView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasFormat(
            QString::fromLatin1(mindaiso_gui::ImagePathsMime))) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

QString LocalStorageView::targetDirectory(const QPoint &pos) const
{
    auto *fsModel = qobject_cast<QFileSystemModel *>(model());
    if (fsModel == nullptr) {
        return QDir::homePath();
    }
    const QModelIndex index = indexAt(pos);
    if (index.isValid()) {
        const QString path = fsModel->filePath(index);
        return QFileInfo(path).isDir() ? path
                                       : QFileInfo(path).absolutePath();
    }
    const QString root = fsModel->filePath(rootIndex());
    return root.isEmpty() ? fsModel->rootPath() : root;
}

void LocalStorageView::dropEvent(QDropEvent *event)
{
    const QString format = QString::fromLatin1(mindaiso_gui::ImagePathsMime);
    if (!event->mimeData()->hasFormat(format)) {
        event->ignore();
        return;
    }
    QByteArray payload = event->mimeData()->data(format);
    QDataStream stream(&payload, QIODevice::ReadOnly);
    QStringList paths;
    stream >> paths;
    if (stream.status() != QDataStream::Ok || paths.isEmpty()) {
        event->ignore();
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QPoint pos = event->position().toPoint();
#else
    const QPoint pos = event->pos();
#endif
    const QString target = targetDirectory(pos);
    if (target.isEmpty()) {
        event->ignore();
        return;
    }
    emit imagePathsDropped(paths, target);
    event->acceptProposedAction();
}
