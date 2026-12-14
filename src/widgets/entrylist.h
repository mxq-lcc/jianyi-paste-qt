#pragma once

#include "core/entry.h"
#include <QListView>
#include <QSet>

namespace jy {

class EntryModel;

class EntryList final : public QListView {
    Q_OBJECT
public:
    explicit EntryList(QWidget *parent = nullptr);
    void display(const Entries &entries, bool history, int columns, bool reorder, bool quick);
    Entry current() const { return entries().value(currentRow()); }
    int currentRow() const { return currentIndex().row(); }
    int count() const { return model()->rowCount(); }
    void setCurrentRow(int row) { setCurrentIndex(model()->index(row, 0)); }
    void setCount(int row, int count);
    int columns() const { return m_columns; }
    const Entries &entries() const;
    bool history() const { return m_history; }
    void setHistoryFile(const QString &file) { m_file = file; }
    void requestThumbnail(const Entry &entry, const QString &key);
    void releaseImages();

signals:
    void moved(const QString &from, const QString &to);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void layoutCells();
    EntryModel *m_model;
    QString m_file;
    QSet<QString> m_pending;
    int m_columns = 1, m_requested = 1;
    bool m_history = false, m_reorder = false, m_quick = false;
    QPoint m_origin;
    int m_dragRow = -1;
    bool m_dragging = false;
};

} // namespace jy
