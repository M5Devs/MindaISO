// LocalStorageView.h - local filesystem browser that accepts image-path drops.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPoint>
#include <QStringList>
#include <QTreeView>

class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;

class LocalStorageView : public QTreeView {
    Q_OBJECT
public:
    explicit LocalStorageView(QWidget *parent = nullptr);

signals:
    void imagePathsDropped(const QStringList &paths, const QString &targetDir);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QString targetDirectory(const QPoint &pos) const;
};
