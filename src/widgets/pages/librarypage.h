#pragma once

#include "core/entry.h"
#include <QWidget>

class QLineEdit;
class QTabBar;
class QLabel;
class QHBoxLayout;
class QPushButton;

namespace jy {
class EntryList;
class OrbitManager;

class LibraryPage final : public QWidget {
    Q_OBJECT
public:
    enum Source { Snippets, History, Presets };
    LibraryPage(OrbitManager *manager, Source source, bool quick = false);
    void focusSearch();
    void refresh();
    void addEntry();
    void copySelected();

signals:
    void picked();

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void filter();
    void updateCount(const QString &id, int count);
    void edit();
    void remove();
    void preview();
    void merge(const Entries &items);
    void menu(QPoint pos);
    void updateActions();

    OrbitManager *m_manager;
    Source m_source;
    bool m_quick;
    bool m_dirty = true;
    Entries m_presets;
    QLineEdit *m_search;
    QTabBar *m_tabs;
    EntryList *m_list;
    QLabel *m_count;
    QPushButton *m_view = nullptr, *m_frequency = nullptr, *m_pin = nullptr;
    QList<QPushButton *> m_actions;
};

} // namespace jy
