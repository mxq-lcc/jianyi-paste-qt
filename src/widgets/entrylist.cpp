#include "widgets/entrylist.h"
#include "managers/thememanager.h"
#include "services/clipboardservice.h"
#include "services/historyrepository.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>

#include <QApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>

namespace jy {

class EntryModel final : public QAbstractListModel {
public:
    explicit EntryModel(QObject *parent) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : int(items.size());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= items.size()) return {};
        const auto &entry = items.at(index.row());
        if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)
            return entry.name.isEmpty() ? entry.preview().left(120) : entry.name;
        if (role == Qt::AccessibleDescriptionRole) return entry.category;
        return {};
    }

    void replace(const Entries &entries)
    {
        beginResetModel();
        items = entries;
        endResetModel();
    }

    Entries items;
};

class CardDelegate final : public QStyledItemDelegate {
public:
    explicit CardDelegate(EntryList *list) : QStyledItemDelegate(list), m_list(list) {}
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return m_list->gridSize();
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        if (index.row() >= m_list->entries().size()) return;
        const auto &e = m_list->entries().at(index.row());
        const bool list = m_list->columns() == 1;
        const bool dark = ThemeManager::dark();
        const bool selected = opt.state & QStyle::State_Selected;
        const bool hover = opt.state & QStyle::State_MouseOver;
        const QColor muted(dark ? "#a1b2c7" : "#60738b");
        const QColor accent(dark ? "#5adeca" : "#0b766c");
        const auto card = opt.rect.adjusted(1, 1, -9, -9);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(selected || hover ? accent : QColor(dark ? "#334254" : "#dce4ed"), selected ? 1.5 : 1));
        p->setBrush(selected ? QColor(dark ? "#163638" : "#f1fbf8") : QColor(dark ? "#1c2633" : "#ffffff"));
        p->drawRoundedRect(card, 10, 10);
        const auto box = card.adjusted(15, 10, -15, -10);
        auto text = [&](QRect rect, QString value, int size, QColor color, bool bold = false, bool right = false) {
            auto font = opt.font;
            font.setPixelSize(size);
            font.setWeight(bold ? QFont::DemiBold : QFont::Normal);
            p->setFont(font);
            p->setPen(color);
            const auto elided = p->fontMetrics().elidedText(value, Qt::ElideRight, qMax(0, rect.width()));
            p->drawText(rect, Qt::AlignVCenter | (right ? Qt::AlignRight : Qt::AlignLeft), elided);
        };

        QString name = e.name, description = e.content.left(200).simplified(), tag = e.category;
        if (m_list->history()) {
            tag = e.kind() == "image" ? tr("图片") : e.files.isEmpty() ? tr("文本") : tr("文件");
            if (e.truncatedFrom) tag = tr("已截断");
            name = e.files.isEmpty() ? description : QFileInfo(e.files.first()).fileName();
            if (e.kind() == "image") name = tr("剪贴板图片");
            if (e.pinned) name.prepend(tr("置顶  ·  "));
            description = QDateTime::fromString(e.updated, Qt::ISODateWithMs).toLocalTime().toString("MM-dd HH:mm");
            if (!e.files.isEmpty()) description += tr("   ·   %1 个文件").arg(e.files.size());
            description += tr("   ·   %1 次").arg(e.count);
        }
        int left = box.left();
        if (e.kind() == "image") {
            const QString key = "img/" + e.id + e.updated;
            QPixmap thumb;
            if (!QPixmapCache::find(key, &thumb)) {
                if (m_list->history()) m_list->requestThumbnail(e, key);
                else {
                    thumb = QPixmap::fromImage(ClipboardService::decode(e.image).scaled(84, 84, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    QPixmapCache::insert(key, thumb);
                }
            }
            if (!thumb.isNull()) {
                const auto fitted = thumb.size().scaled(36, 36, Qt::KeepAspectRatio);
                p->drawPixmap(QRect(QPoint(left, box.top() + 2), fitted), thumb);
            }
            left += 46;
        }

        const int tagWidth = qMin(list ? 128 : 102, box.width() / 2);
        const int titleWidth = box.right() - left - (list ? tagWidth + 5 : 0);
        text({left, box.y(), titleWidth, 22}, name, 15, opt.palette.text().color(), true);
        if (list) {
            text({left, box.y() + 23, titleWidth, 20}, description, 12, muted);
            text({box.right() - tagWidth, box.top(), tagWidth, box.height()}, tag, 12, accent, true, true);
        } else {
            const int available = box.right() - left;
            QFont f = opt.font;
            f.setPixelSize(13);
            QTextLayout layout(description, f);
            QTextOption option;
            option.setWrapMode(QTextOption::WrapAnywhere);
            layout.setTextOption(option);
            layout.beginLayout();
            auto first = layout.createLine();
            if (first.isValid()) first.setLineWidth(qMax(1, available));
            layout.endLayout();
            const auto length = first.isValid() ? first.textLength() : 0;
            text({left, box.y() + 28, available, 19}, description.left(length), 13, muted);
            text({left, box.y() + 48, available, 19}, description.mid(length), 13, muted);
            const int foot = box.bottom() - 20;
            p->setPen(Qt::NoPen);
            p->setBrush(accent);
            p->drawEllipse(QPoint(box.left() + 4, foot + 10), 3, 3);
            text({box.x() + 14, foot, box.width() - 78, 20}, tag, 12, accent);
            if (e.count > 0)
                text({box.right() - 66, foot, 66, 20}, tr("%1 次").arg(e.count), 12, muted, false, true);
        }
        p->restore();
    }

private:
    EntryList *m_list;
};

EntryList::EntryList(QWidget *parent) : QListView(parent), m_model(new EntryModel(this))
{
    setModel(m_model);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setObjectName("entryList");
    setViewMode(QListView::IconMode);
    setMovement(QListView::Static);
    setResizeMode(QListView::Adjust);
    setWrapping(true);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setItemDelegate(new CardDelegate(this));
    setMouseTracking(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
}

const Entries &EntryList::entries() const
{
    return m_model->items;
}

void EntryList::releaseImages()
{
    for (auto &e : m_model->items) if (!e.image.isEmpty()) e.releasePayload();
}

void EntryList::requestThumbnail(const Entry &entry, const QString &key)
{
    if (m_pending.contains(key)) return;
    m_pending.insert(key);
    auto *watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, key] {
        const auto image = watcher->result();
        watcher->deleteLater();
        m_pending.remove(key);
        if (!image.isNull()) {
            QPixmapCache::insert(key, QPixmap::fromImage(image));
            viewport()->update();
        }
    });
    static QThreadPool pool;
    pool.setMaxThreadCount(2);
    watcher->setFuture(QtConcurrent::run(&pool, [file=m_file, entry] {
        QString error;
        Entries batch{entry};
        if (!HistoryRepository::hydrate(file, batch, error, true)) return QImage{};
        return ClipboardService::decode(batch.first().image).scaled(84, 84, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }));
}

void EntryList::setCount(int row, int count)
{
    m_model->items[row].count = count;
    viewport()->update(visualRect(m_model->index(row)));
}

void EntryList::layoutCells()
{
    m_columns = qBound(1, viewport()->width() / 185, m_requested);
    // IconMode 在刚好整除时仍会为末尾留一像素，避免最后一列被换行。
    const int rows = qMax(1, qRound(viewport()->height() / 124.0));
    const int height = m_columns == 1 ? 74 : qBound(114, viewport()->height() / rows, 142);
    const QSize cell(qMax(1, (viewport()->width() - 1) / m_columns), height);
    if (cell != gridSize()) setGridSize(cell);
}

void EntryList::display(const Entries &entries, bool history, int columns, bool reorder, bool quick)
{
    const auto previous = current().id;
    const int offset = verticalScrollBar()->value();
    m_model->replace(entries);
    m_history = history;
    m_reorder = reorder;
    m_quick = quick;
    m_requested = columns;
    layoutCells();
    int selected = 0;
    for (int i = 0; i < entries.size(); ++i) {
        if (entries.at(i).id == previous) {
            selected = i;
            break;
        }
    }
    setCurrentRow(selected);
    if (selected > 0) verticalScrollBar()->setValue(offset);
    viewport()->update();
}

void EntryList::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    layoutCells();
}

void EntryList::paintEvent(QPaintEvent *event)
{
    QListView::paintEvent(event);
    if (count()) return;
    QPainter p(viewport());
    p.setPen(palette().placeholderText().color());
    p.drawText(viewport()->rect(), Qt::AlignCenter, m_history ? tr("暂无匹配的复制记录") : tr("暂无匹配的词条"));
}

void EntryList::mousePressEvent(QMouseEvent *event)
{
    m_origin = event->pos();
    m_dragRow = m_reorder && event->button() == Qt::LeftButton ? indexAt(m_origin).row() : -1;
    m_dragging = false;
    QListView::mousePressEvent(event);
}

void EntryList::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->buttons() & Qt::LeftButton) && m_dragRow >= 0
        && (event->pos() - m_origin).manhattanLength() > QApplication::startDragDistance()) {
        m_dragging = true;
        viewport()->setCursor(Qt::ClosedHandCursor);
    }
    const auto index = indexAt(event->pos());
    if (index.isValid() && (m_dragging || (m_quick && !event->buttons()))) setCurrentIndex(index);
    if (!m_dragging) QListView::mouseMoveEvent(event);
}

void EntryList::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragging) {
        m_dragging = false;
        viewport()->unsetCursor();
        const int target = indexAt(event->pos()).row();
        if (target >= 0 && target != m_dragRow)
            emit moved(entries().value(m_dragRow).id, entries().value(target).id);
        m_dragRow = -1;
        return;
    }
    QListView::mouseReleaseEvent(event);
}

} // namespace jy
