// ImageTreeView.cpp - tree view that accepts host-file drops.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ImageTreeView.h"

#include "MimeTypes.h"

#include <QDataStream>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QIODevice>
#include <QMimeData>
#include <QUrl>

ImageTreeView::ImageTreeView(QWidget *parent) : QTreeWidget(parent)
{
    setHeaderLabels({tr("Name"), tr("Size"), tr("Modified"), tr("Type")});
    setColumnWidth(0, 360);
    setColumnWidth(1, 100);
    setColumnWidth(2, 150);
    setColumnWidth(3, 90);
    setRootIsDecorated(true);
    setAlternatingRowColors(true);
    setUniformRowHeights(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSortingEnabled(true);
    sortItems(0, Qt::AscendingOrder);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);
}

void ImageTreeView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void ImageTreeView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
        return;
    }
    event->ignore();
}

void ImageTreeView::dropEvent(QDropEvent *event)
{
    if (!event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            paths << url.toLocalFile();
        }
    }
    if (paths.isEmpty()) {
        event->ignore();
        return;
    }
    emit filesDropped(paths);
    event->acceptProposedAction();
}

void ImageTreeView::startDrag(Qt::DropActions supportedActions)
{
    Q_UNUSED(supportedActions);
    QStringList paths;
    for (QTreeWidgetItem *item : selectedItems()) {
        const QString path = item->data(0, PathRole).toString();
        if (!path.isEmpty() && path != QStringLiteral("/")) {
            paths << path;
        }
    }
    if (paths.isEmpty()) {
        return;
    }

    QByteArray payload;
    QDataStream stream(&payload, QIODevice::WriteOnly);
    stream << paths;

    auto *mime = new QMimeData;
    mime->setData(QString::fromLatin1(mindaiso_gui::ImagePathsMime), payload);
    QDrag drag(this);
    drag.setMimeData(mime);
    (void)drag.exec(Qt::CopyAction);
}
