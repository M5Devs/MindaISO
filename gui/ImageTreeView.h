// ImageTreeView.h - tree view that accepts host-file drops.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>
#include <QTreeWidget>

class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;

class ImageTreeView : public QTreeWidget {
    Q_OBJECT
public:
    static constexpr int PathRole = Qt::UserRole;
    static constexpr int DirRole = Qt::UserRole + 1;

    explicit ImageTreeView(QWidget *parent = nullptr);

signals:
    void filesDropped(const QStringList &paths);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void startDrag(Qt::DropActions supportedActions) override;
};
