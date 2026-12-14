#include "widgets/pages/librarypage.h"
#include "managers/orbitmanager.h"
#include "widgets/entrydialogs.h"
#include "widgets/entrylist.h"
#include "widgets/ui.h"

#include "services/historyrepository.h"
#include "services/historysearch.h"
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QJsonArray>
#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPromise>
#include <QShortcut>
#include <QTabBar>

namespace jy {

LibraryPage::LibraryPage(OrbitManager *manager, Source source, bool quick)
    : m_manager(manager), m_source(source), m_quick(quick)
{
    const bool history = source == History, presets = source == Presets;
    auto *layout = ui::page(this);
    if (quick) {
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);
    }
    auto *top = new QHBoxLayout;
    if (!quick) {
        auto *heading = ui::heading(history ? tr("复制记录") : presets ? tr("预置词库") : tr("词条管理"));
        layout->addLayout(heading);
        if (presets) {
            QString error;
            m_presets = LibraryService::presets(error);
            auto *fetch = ui::button(tr("从 GitHub 刷新"), {}, "io");
            auto *all = ui::button(tr("合并全部"), "primary", "plus");
            heading->addWidget(fetch);
            heading->addWidget(all);
            connect(fetch, &QPushButton::clicked, this, [manager, fetch] {
                fetch->setEnabled(false);
                fetch->setText(tr("正在获取…"));
                manager->exchange.fetchPresets();
            });
            connect(&manager->exchange, &ExchangeService::received, this, [this, fetch](const Entries &result, const QString &message) {
                fetch->setEnabled(true);
                fetch->setText(tr("从 GitHub 刷新"));
                if (!message.isEmpty()) emit m_manager->failed(message);
                else {
                    m_presets = result;
                    refresh();
                    m_count->setText(tr("远程预置 · %1 条").arg(result.size()));
                }
            });
            connect(all, &QPushButton::clicked, this, [this] { merge(m_presets); });
        } else if (history) {
            auto *clear = ui::button(tr("清空记录"), "danger", "trash");
            heading->addWidget(clear);
            connect(clear, &QPushButton::clicked, this, [this] {
                if (QMessageBox::question(this, tr("清空记录"), tr("将删除全部复制记录，包括置顶内容。确定清空？"),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes)
                    m_manager->clearHistory();
            });
        } else {
            auto *create = ui::button(tr("新增词条"), "primary", "plus");
            create->setObjectName("newEntry");
            connect(create, &QPushButton::clicked, this, &LibraryPage::addEntry);
            heading->addWidget(create);
            connect(new QShortcut(QKeySequence::New, this), &QShortcut::activated, this, &LibraryPage::addEntry);
        }
    }

    m_search = new QLineEdit;
    m_search->setObjectName("search");
    m_search->setPlaceholderText(history ? tr("搜索复制记录或文件名，支持拼音缩写") : tr("搜索名称、内容或拼音缩写"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(ThemeManager::icon("search"), QLineEdit::LeadingPosition);
    top->addWidget(m_search, 1);
    if (!history) {
        m_view = ui::button({});
        top->addWidget(m_view);
        connect(m_view, &QPushButton::clicked, this, [this] {
            const bool list = m_manager->config.get("menuViewMode") == "list";
            m_manager->update({{"menuViewMode", list ? "cards" : "list"}});
        });
    }
    if (source == Snippets) {
        m_frequency = ui::button(tr("频率优先"));
        m_frequency->setCheckable(true);
        top->addWidget(m_frequency);
        connect(m_frequency, &QPushButton::clicked, this, [this](bool on) {
            if (!m_manager->update({{"frequencyFirst", on}})) m_frequency->setChecked(!on);
        });
    }
    layout->addLayout(top);
    m_tabs = new QTabBar;
    m_tabs->setObjectName("categoryTabs");
    m_tabs->setDrawBase(false);
    m_tabs->setExpanding(false);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setMovable(source == Snippets);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_tabs);
    m_list = new EntryList;
    layout->addWidget(m_list, 1);
    auto *bottom = new QHBoxLayout;
    m_count = ui::label({}, "muted");
    bottom->addWidget(m_count);
    if (history) {
        m_index = std::make_shared<HistorySearch>();
        m_list->setHistoryFile(manager->clipboard.database());
        connect(&manager->clipboard, &ClipboardService::saved, this, [this] {
            for (auto &e : m_results) e.releasePayload();
            m_list->releaseImages();
        });
        m_prev = ui::button("‹");
        m_next = ui::button("›");
        m_prev->setObjectName("previousPage");
        m_next->setObjectName("nextPage");
        m_prev->setToolTip(tr("上一页 PgUp"));
        m_next->setToolTip(tr("下一页 PgDn"));
        for (auto *button : {m_prev, m_next}) {
            button->setAccessibleName(button->toolTip());
            button->setFixedWidth(38);
            bottom->addWidget(button);
        }
        connect(m_prev, &QPushButton::clicked, this, [this] { setPage(m_page - 1); });
        connect(m_next, &QPushButton::clicked, this, [this] { setPage(m_page + 1); });
    }
    bottom->addStretch();
    if (quick) {
        bottom->addWidget(ui::label(tr("↑ ↓ 选择     Tab 分类     Enter 复制     Esc 收起"), "hint"));
    } else {
        auto action = [&](const QString &text, const QString &role, const QString &icon, auto fn) {
            auto *b = ui::button(text, role, icon);
            connect(b, &QPushButton::clicked, this, fn);
            bottom->addWidget(b);
            m_actions << b;
            return b;
        };
        action(tr("预览"), {}, {}, &LibraryPage::preview);
        if (history) m_pin = action(tr("置顶"), {}, {}, [this] { m_manager->pin(m_list->current().id); });
        if (!presets) {
            action(history ? tr("存为词条") : tr("编辑"), {}, "edit", &LibraryPage::edit);
            action(tr("删除"), "danger", {}, &LibraryPage::remove);
        } else {
            action(tr("添加到词库"), {}, "plus", [this] { merge({m_list->current()}); });
        }
        action(tr("复制"), "primary", "copy", &LibraryPage::copySelected);
    }
    layout->addLayout(bottom);
    connect(m_search, &QLineEdit::textChanged, this, [this] { m_page = 0; filter(); m_list->setCurrentRow(0); });
    connect(m_tabs, &QTabBar::currentChanged, this, [this] { m_page = 0; filter(); m_list->setCurrentRow(0); });
    connect(m_tabs, &QTabBar::tabMoved, this, [this] {
        QJsonArray categories;
        for (int i = 0; i < m_tabs->count(); ++i)
            if (!m_tabs->tabData(i).toString().isEmpty()) categories.append(m_tabs->tabData(i).toString());
        m_manager->update({{"categories", categories}});
    }, Qt::QueuedConnection);
    connect(m_list, &EntryList::moved, manager, &OrbitManager::reorder);
    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, &LibraryPage::updateActions);
    connect(m_list, &EntryList::customContextMenuRequested, this, &LibraryPage::menu);
    if (quick) connect(m_list, &EntryList::clicked, this, &LibraryPage::copySelected);
    else connect(m_list, &EntryList::doubleClicked, this, &LibraryPage::preview);
    if (history) connect(&manager->clipboard, &ClipboardService::changed, this, [this] {
        if (m_manager->clipboard.items().isEmpty()) {
            ++m_index->generation;
            m_index = std::make_shared<HistorySearch>();
            m_page = 0;
        }
        refresh();
    });
    else if (!presets) {
        connect(&manager->library, &LibraryService::changed, this, &LibraryPage::refresh);
        connect(&manager->library, &LibraryService::countChanged, this, &LibraryPage::updateCount);
    }
    if (!history) connect(&manager->config, &ConfigManager::changed, this, [this](const QJsonObject &keys) {
        if (keys.contains("menuViewMode") || keys.contains("cardColumns") || keys.contains("theme")
            || (m_source == Snippets && (keys.contains("frequencyFirst") || keys.contains("categories"))))
            refresh();
    });
    m_search->installEventFilter(this);
    m_list->installEventFilter(this);
    auto *find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, this, &LibraryPage::focusSearch);
}

void LibraryPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_dirty) refresh();
}

void LibraryPage::hideEvent(QHideEvent *event)
{
    m_enterPending = false;
    if (m_searching) {
        ++m_index->generation;
        m_searching = false;
        m_dirty = true;
    }
    QWidget::hideEvent(event);
}

void LibraryPage::updateCount(const QString &id, int count)
{
    if (!isVisible()) {
        m_dirty = true;
        return;
    }
    const auto &entries = m_list->entries();
    for (int row = 0; row < entries.size(); ++row) {
        const auto &item = entries.at(row);
        if (item.id != id) continue;
        // 搜索按匹配度排序。无搜索时仅当名次可能变化才重新排序。
        if (row && m_search->text().trimmed().isEmpty()
            && (m_frequency->isChecked() || (item.order < 0 && entries.at(row - 1).order < 0))
            && entries.at(row - 1).count <= count) filter();
        else m_list->setCount(row, count);
        return;
    }
}

void LibraryPage::refresh()
{
    if (!isVisible()) {
        m_dirty = true;
        if (m_source == History) {
            ++m_index->generation;
            m_results.clear();
            if (m_list->count()) m_list->display({}, true, 1, false, m_quick);
        }
        return;
    }
    m_dirty = false;
    const QStringList groups = m_source == History ? QStringList{"text","image","files"}
        : m_source == Presets ? LibraryService::categories(m_presets) : m_manager->categories();
    bool same = m_tabs->count() == groups.size() + 1 && m_tabs->tabData(0).toString().isEmpty();
    for (int i = 0; same && i < groups.size(); ++i)
        same = m_tabs->tabData(i + 1).toString() == groups[i];
    if (!same) {
        const QString active = m_tabs->tabData(m_tabs->currentIndex()).toString();
        const QSignalBlocker block(m_tabs);
        while (m_tabs->count()) m_tabs->removeTab(m_tabs->count() - 1);
        m_tabs->addTab(tr("全部"));
        const QStringList types{tr("文本"), tr("图片"), tr("文件")};
        for (int i = 0; i < groups.size(); ++i) {
            QString label = m_source == History ? types[i] : groups[i];
            const int n = m_tabs->addTab(label.replace("&", "&&"));
            m_tabs->setTabData(n, groups[i]);
            if (groups[i] == active) m_tabs->setCurrentIndex(n);
        }
    }
    filter();
}

void LibraryPage::filter()
{
    const auto &config = m_manager->config;
    const bool history = m_source == History;
    const bool list = history || config.get("menuViewMode") == "list";
    const bool frequency = m_frequency && config.get("frequencyFirst").toBool();
    const auto &items = history ? m_manager->clipboard.items() :
                        m_source == Presets ? m_presets : m_manager->library.items();
    if (history) {
        const auto query = m_search->text().trimmed();
        const auto kind = m_tabs->tabData(m_tabs->currentIndex()).toString();
        const auto request = ++m_index->generation;
        m_enterPending = false;
        m_searching = false;
        m_skipped = 0;
        if (query.isEmpty()) {
            m_results = LibraryService::filter(items, {}, kind, false, true);
            showHistoryPage();
            return;
        }
        const auto file = m_manager->clipboard.database();
        auto done = [this, request, index=m_index](HistorySearch::Result result) {
            if (index != m_index || m_index->generation != request) return;
            const bool copy = m_enterPending;
            m_searching = false;
            m_enterPending = false;
            m_skipped = result.skipped;
            m_results = std::move(result.items);
            showHistoryPage();
            if (!result.error.isEmpty()) {
                m_count->setText(result.error);
                return;
            }
            // 回车只对本次查询生效。窗口失焦或首条读取失败时不自动改贴另一条。
            if (copy && isVisible() && isActiveWindow() && !QApplication::activeModalWidget()
                && !QApplication::activePopupWidget() && !m_results.isEmpty()
                && m_list->current().id == m_results.first().id) copySelected();
        };
        if (items.size() <= 50 && m_manager->clipboard.usage() < 512 * 1024) {
            done(m_index->find(file, items, query, kind, request));
        } else {
            m_results.clear();
            showHistoryPage();
            m_searching = true;
            m_count->setText(tr("正在搜索…"));
            auto *watcher = new QFutureWatcher<HistorySearch::Result>(this);
            connect(watcher, &QFutureWatcherBase::progressValueChanged, this,
                    [this, request, index=m_index, total=items.size()](int n) {
                if (m_searching && index == m_index && request == index->generation && n > 0)
                    m_count->setText(tr("正在搜索 %1 / %2…").arg(n).arg(total));
            });
            connect(watcher, &QFutureWatcherBase::finished, this, [watcher, done] {
                done(watcher->result());
                watcher->deleteLater();
            });
            watcher->setFuture(QtConcurrent::run([index=m_index, file, items, query, kind, request]
                                                  (QPromise<HistorySearch::Result> &promise) {
                promise.setProgressRange(0, int(items.size()));
                promise.addResult(index->find(file, items, query, kind, request, [&](qsizetype n) {
                    promise.setProgressValue(int(n));
                }));
            }));
        }
        return;
    }
    const auto results = LibraryService::filter(items, m_search->text(), m_tabs->tabData(m_tabs->currentIndex()).toString(),
                                                frequency, history);
    if (m_frequency) m_frequency->setChecked(frequency);
    if (m_view) {
        m_view->setIcon(ThemeManager::icon(list ? "library" : "menu"));
        m_view->setText(list ? tr("卡片") : tr("列表"));
    }
    m_list->display(results, history, list ? 1 : qBound(2, config.get("cardColumns").toInt(3), 4),
                    m_source == Snippets && !frequency && m_search->text().isEmpty(), m_quick);
    m_count->setText(results.size() == items.size() ? tr("共 %1 条").arg(items.size())
                                                   : tr("%1 / %2 条").arg(results.size()).arg(items.size()));
    updateActions();
}

static constexpr int pageSize = 50;

void LibraryPage::setPage(int page)
{
    if (page < 0 || page * pageSize >= m_results.size()) return;
    m_page = page;
    showHistoryPage();
    m_list->setCurrentRow(0);
    m_list->scrollToTop();
}

void LibraryPage::showHistoryPage()
{
    const int pages = qMax(1, (int(m_results.size()) + pageSize - 1) / pageSize);
    m_page = qBound(0, m_page, pages - 1);
    m_prev->setVisible(pages > 1);
    m_next->setVisible(pages > 1);
    m_prev->setEnabled(m_page > 0);
    m_next->setEnabled(m_page + 1 < pages);
    Entries page = m_results.mid(m_page * pageSize, pageSize);
    QString error;
    QSet<QString> unreadable;
    if (!HistoryRepository::hydrate(m_manager->clipboard.database(), page, error, false, &unreadable))
        page.clear();
    else if (!unreadable.isEmpty())
        page.removeIf([&](const Entry &entry) { return unreadable.contains(entry.id); });
    m_list->display(page, true, 1, false, m_quick);
    auto summary = tr("%1 条 · %2/%3 页").arg(m_results.size()).arg(m_page + 1).arg(pages);
    const auto skipped = m_skipped + unreadable.size();
    if (skipped) summary += tr(" · 跳过 %1 条不可读记录").arg(skipped);
    m_count->setText(error.isEmpty() ? summary : error);
    updateActions();
}

Entry LibraryPage::selected()
{
    auto entry = m_list->current();
    QString error;
    if (m_source == History && !m_manager->clipboard.resolve(entry, error)) {
        emit m_manager->failed(error);
        return {};
    }
    return entry;
}

void LibraryPage::updateActions()
{
    for (auto *a : std::as_const(m_actions)) a->setEnabled(m_list->currentRow() >= 0);
    if (m_pin) m_pin->setText(m_list->current().pinned ? tr("取消置顶") : tr("置顶"));
}

void LibraryPage::focusSearch()
{
    m_search->setFocus();
    m_search->selectAll();
}

void LibraryPage::merge(const Entries &items)
{
    const int n = m_manager->merge(items);
    if (n >= 0) m_count->setText(tr("新增 %1 条，已跳过 %2 条").arg(n).arg(items.size() - n));
}

void LibraryPage::addEntry()
{
    Entry e;
    e.category = m_tabs->tabData(m_tabs->currentIndex()).toString();
    if (EntryDialogs::edit(this, m_manager, e)) {
        m_search->clear();
        m_tabs->setCurrentIndex(0);
        m_list->setCurrentRow(0);
    }
}

void LibraryPage::copySelected()
{
    const auto entry = selected();
    if (entry.id.isEmpty()) return;
    if (entry.truncatedFrom && QMessageBox::question(this, tr("已截断"),
        tr("原文长度 %1，记录只保留前 %2 个 UTF-16 码元。继续复制？").arg(entry.truncatedFrom).arg(entry.content.size()),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    if (EntryDialogs::copy(this, m_manager, entry, m_source == Snippets)) {
        if (m_quick) emit picked();
        else m_count->setText(tr("已复制"));
    }
}

void LibraryPage::edit()
{
    auto e = selected();
    if (e.id.isEmpty()) return;
    if (m_source == History) {
        if (QMessageBox::question(this, tr("存为词条"),
            tr("词库使用明文保存。请确认这条记录可以存入词库。"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        e.id.clear();
        e.content = e.preview();
        e.files.clear();
        e.name = e.image.isEmpty() ? e.content.trimmed().section('\n', 0, 0).left(26) : tr("剪贴板图片");
        e.count = 0;
    }
    if (EntryDialogs::edit(this, m_manager, e) && m_source == History) m_count->setText(tr("已存为词条"));
}

void LibraryPage::remove()
{
    const auto id = m_list->current().id;
    if (id.isEmpty()) return;
    if (QMessageBox::question(this, tr("确认删除"), tr("确定删除所选内容？此操作无法撤销。"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes)
        m_manager->remove(id, m_source == History);
}

void LibraryPage::preview()
{
    const auto e = selected();
    if (!e.id.isEmpty()) EntryDialogs::preview(this, e);
}

void LibraryPage::menu(QPoint pos)
{
    const int row = m_list->indexAt(pos).row();
    if (row < 0) return;
    m_list->setCurrentRow(row);
    QMenu menu(this);
    menu.addAction(tr("复制"), this, &LibraryPage::copySelected);
    if (m_source == Snippets && m_list->current().image.isEmpty()) {
        menu.addAction(tr("按原文复制"), this, [this] {
            auto entry = m_list->current();
            entry.literal = true;
            if (!m_manager->copy(entry, {}, true)) return;
            if (m_quick) emit picked();
            else m_count->setText(tr("已复制"));
        });
    }
    menu.addAction(tr("查看全文"), this, &LibraryPage::preview);
    if (m_source == Presets) menu.addAction(tr("添加到词库"), this, [this] { merge({m_list->current()}); });
    else {
        if (m_source == History)
            menu.addAction(m_list->current().pinned ? tr("取消置顶") : tr("置顶"), this, [this] { m_manager->pin(m_list->current().id); });
        menu.addAction(m_source == History ? tr("存为词条") : tr("编辑"), this, &LibraryPage::edit);
        menu.addAction(tr("删除"), this, &LibraryPage::remove);
    }
    menu.exec(m_list->viewport()->mapToGlobal(pos));
}

bool LibraryPage::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::FocusOut || event->type() == QEvent::WindowDeactivate)
        m_enterPending = false;
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        const int k = key->key();
        if (k == Qt::Key_Escape) m_enterPending = false;
        if (m_source == History && (k == Qt::Key_PageDown || k == Qt::Key_PageUp)) {
            setPage(m_page + (k == Qt::Key_PageDown ? 1 : -1));
            return true;
        }
        if (k == Qt::Key_Return || k == Qt::Key_Enter) {
            if (key->isAutoRepeat()) return true;
            if (m_searching) m_enterPending = true;
            else copySelected();
            return true;
        }
        if (m_quick && m_tabs->count() && (k == Qt::Key_Tab || k == Qt::Key_Backtab) && !(key->modifiers() & Qt::ControlModifier)) {
            const int n = m_tabs->count();
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + (k == Qt::Key_Tab ? 1 : -1) + n) % n);
            return true;
        }
        const bool horizontal = watched == m_search && m_search->text().isEmpty();
        int delta = 0;
        if (k == Qt::Key_Down) delta = m_list->columns();
        if (k == Qt::Key_Up) delta = -m_list->columns();
        if (horizontal && k == Qt::Key_Left) delta = -1;
        if (horizontal && k == Qt::Key_Right) delta = 1;
        if (delta && m_list->count()) {
            m_list->setCurrentRow(qBound(0, m_list->currentRow() + delta, m_list->count() - 1));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace jy
