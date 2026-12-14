#include "widgets/pages/exchangepage.h"
#include "managers/orbitmanager.h"
#include "widgets/ui.h"

#include <QDate>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QProgressDialog>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace jy {

ExchangePage::ExchangePage(OrbitManager *manager) : m_manager(manager)
{
    auto *layout = ui::page(this);
    layout->addLayout(ui::heading(tr("导入导出")));
    auto *body = ui::scrollBody(layout);
    auto *import = ui::panel(body, tr("导入词条"));
    auto *instructions = ui::label(tr("支持星环贴 JSON、Excel 工作簿、CSV 和 Espanso YAML。导入时跳过名称、分类、正文和图片都相同的条目。"), "muted");
    instructions->setWordWrap(true);
    import->addWidget(instructions);
    auto *choose = ui::button(tr("选择导入文件"), "primary", "folder");
    import->addWidget(choose, 0, Qt::AlignLeft);
    auto *backup = ui::panel(body, tr("导出与备份"));
    auto *details = ui::label(tr("JSON 保留图片、排序和复制次数。Excel 仅导出分类、名称和正文。备份不包含复制记录和 AI 密钥。"), "muted");
    details->setWordWrap(true);
    backup->addWidget(details);
    auto *actions = new QHBoxLayout;
    auto *json = ui::button(tr("导出 JSON"));
    auto *xlsx = ui::button(tr("导出 Excel"));
    actions->addWidget(json);
    actions->addWidget(xlsx);
    auto *recover = ui::button(tr("恢复 JSON 备份"));
    actions->addWidget(recover);
    actions->addStretch();
    backup->addLayout(actions);
    auto *folder = ui::panel(body, tr("词库目录"));
    auto *folderRow = new QHBoxLayout;
    auto *path = ui::label(QDir::toNativeSeparators(manager->library.file()), "muted");
    path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    path->setWordWrap(true);
    auto *browse = ui::button(tr("打开目录"), {}, "folder");
    folderRow->addWidget(path, 1);
    folderRow->addWidget(browse);
    folder->addLayout(folderRow);
    auto *switchRow = new QHBoxLayout;
    auto *change = ui::button(tr("更改目录"));
    auto *restore = ui::button(tr("使用默认目录"));
    switchRow->addWidget(change);
    switchRow->addWidget(restore);
    switchRow->addStretch();
    folder->addLayout(switchRow);
    auto *hint = ui::label(tr("可选择同步盘目录。仅切换词库，复制记录、设置与密钥留在本机。"), "muted");
    hint->setWordWrap(true);
    folder->addWidget(hint);
    m_feedback = ui::label({}, "notice");
    m_feedback->setWordWrap(true);
    body->addWidget(m_feedback);
    body->addStretch();
    connect(choose, &QPushButton::clicked, this, [this] { importEntries(); });
    connect(recover, &QPushButton::clicked, this, [this] { importEntries(true); });
    connect(json, &QPushButton::clicked, this, [this] { exportEntries(false); });
    connect(xlsx, &QPushButton::clicked, this, [this] { exportEntries(true); });
    connect(browse, &QPushButton::clicked, this, [manager] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(manager->library.file()).absolutePath()));
    });
    const auto select = [this, manager, path](const QString &directory) {
        const auto file = directory.isEmpty() ? manager->config.path("snippets.json") :
            QDir(directory).filePath("orbit-snippets.json");
        if (QFileInfo(file) == QFileInfo(manager->library.file())) return;
        const auto prompt = QFileInfo::exists(file)
            ? tr("目标已有词库。切换后显示目标内容，两边的文件都会保留，不自动合并。继续？")
            : tr("将当前词库复制到新目录并切换，原文件保留。继续？");
        if (QMessageBox::question(this, tr("切换词库"), prompt) != QMessageBox::Yes) return;
        if (manager->selectLibraryDirectory(directory)) {
            path->setText(QDir::toNativeSeparators(manager->library.file()));
            m_feedback->setText(tr("词库已切换"));
        }
    };
    connect(change, &QPushButton::clicked, this, [this, select] {
        const auto directory = QFileDialog::getExistingDirectory(this, tr("选择词库目录"));
        if (!directory.isEmpty()) select(directory);
    });
    connect(restore, &QPushButton::clicked, this, [select] { select({}); });
}

void ExchangePage::importEntries(bool restore)
{
    const auto file = QFileDialog::getOpenFileName(this, restore ? tr("恢复 JSON 备份") : tr("选择导入文件"), {},
        restore ? tr("词条 (*.json)") : tr("词条 (*.json *.xlsx *.csv *.yml *.yaml)"));
    if (file.isEmpty()) return;
    const auto target = m_manager->library.file();
    auto *progress = new QProgressDialog(tr("正在读取词条…"), tr("取消"), 0, 0, this);
    progress->setWindowModality(Qt::ApplicationModal);
    progress->setMinimumDuration(0);
    progress->show();
    struct Result { Entries entries; QString error; QList<int> skipped; };
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, progress, restore, target] {
        const bool cancel = progress->wasCanceled();
        progress->hide();
        progress->deleteLater();
        watcher->deleteLater();
        if (cancel || target != m_manager->library.file()) return;
        auto [entries, error, skipped] = watcher->result();
        if (!error.isEmpty()) {
            m_feedback->setText(error);
            return;
        }
        if (restore) {
            if (QMessageBox::question(this, tr("恢复 JSON 备份"),
                tr("将当前 %1 条词库备份到词库目录，再替换为备份中的 %2 条。继续吗？")
                    .arg(m_manager->library.items().size()).arg(entries.size()),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
            QString backup;
            if (target != m_manager->library.file()) return;
            m_feedback->setText(m_manager->library.restore(entries, backup, error)
                ? tr("已恢复，原词库备份在 %1").arg(QDir::toNativeSeparators(backup)) : error);
            return;
        }
        auto prompt = tr("已识别 %1 条内容。确认追加到当前词库？").arg(entries.size());
        if (!skipped.isEmpty()) {
            QStringList rows;
            for (const int row : skipped.mid(0, 5)) rows.append(QString::number(row));
            if (skipped.size() > 5) rows.append("…");
            prompt = tr("有 %1 条图片损坏（序号 %2）。是否跳过这些词条，仅合并其余 %3 条？")
                .arg(skipped.size()).arg(rows.join(", ")).arg(entries.size());
        }
        if (QMessageBox::question(this, tr("合并词条"), prompt, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
            != QMessageBox::Yes || target != m_manager->library.file()) return;
        const int added = m_manager->merge(entries);
        if (added >= 0) m_feedback->setText(tr("成功导入 %1 条，跳过重复 %2 条。").arg(added).arg(entries.size() - added));
    });
    watcher->setFuture(QtConcurrent::run([file, restore] {
        Result result;
        result.entries = ExchangeService::importFile(file, result.error, restore, &result.skipped);
        return result;
    }));
}

void ExchangePage::exportEntries(bool excel)
{
    const auto ext = excel ? ".xlsx" : ".json";
    auto file = QFileDialog::getSaveFileName(this, tr("保存词条"),
        QDate::currentDate().toString("yyyyMMdd") + tr("-词条备份-v1") + ext,
        excel ? tr("工作簿 (*.xlsx)") : tr("词条 (*.json)"));
    if (file.isEmpty()) return;
    if (!file.endsWith(ext, Qt::CaseInsensitive)) {
        file += ext;
        if (QFileInfo::exists(file) && QMessageBox::question(this, tr("覆盖文件"), tr("目标文件已存在，确认替换？")) != QMessageBox::Yes)
            return;
    }
    if (QFileInfo(file) == QFileInfo(m_manager->config.path("settings.json")) ||
        QFileInfo(file) == QFileInfo(m_manager->library.file()) ||
        QFileInfo(file) == QFileInfo(m_manager->config.path("snippets.json"))) {
        m_feedback->setText(tr("请选择其他文件，以免覆盖当前数据。"));
        return;
    }
    QString error;
    m_feedback->setText(ExchangeService::exportFile(m_manager->library.items(), file, error)
        ? tr("已导出到 %1").arg(QDir::toNativeSeparators(file)) : error);
}

} // namespace jy
