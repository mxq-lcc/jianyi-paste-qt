#include "services/exchangeservice.h"
#include "core/configmanager.h"
#include "services/libraryservice.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QVersionNumber>
#include <xlsxdocument.h>
#include <xlsxworksheet.h>
#include <yaml-cpp/yaml.h>

namespace jy {

static constexpr int maxItems = 5000;

static Entries parseTable(const QList<QStringList> &rows, bool excel, QString &error)
{
    const auto headers = rows.value(0);
    const auto column = [&](const QStringList &names) {
        for (int i = 0; i < headers.size(); ++i)
            if (names.contains(headers[i].trimmed().toLower())) return i;
        return -1;
    };
    const int name = column({"名称", "标题", "name", "title", "trigger", "snippet", "abbreviation"});
    const int category = column({"分类", "类别", "分组", "大类", "category"});
    const int text = column({"内容", "正文", "描述", "content", "text", "replace", "description"});
    if (text < 0) {
        error = ExchangeService::tr("请在首行提供「内容」或 Text 列。");
        return {};
    }
    QString lastCategory;
    Entries entries;
    for (int i = 1; i < rows.size(); ++i) {
        const auto &row = rows[i];
        if (!excel || !row.value(category).trimmed().isEmpty()) lastCategory = row.value(category);
        if (row.value(text).trimmed().isEmpty()) continue;
        entries << Entry::read({{"name", row.value(name)}, {"category", lastCategory}, {"content", row.value(text)}});
    }
    return entries;
}

static Entries readCsv(const QString &csv, QString &error)
{
    QList<QStringList> rows;
    QStringList row;
    QString field;
    bool quoted = false;
    for (qsizetype i = 0; i < csv.size(); ++i) {
        const auto c = csv.at(i);
        if (c == '"') {
            if (quoted && i + 1 < csv.size() && csv.at(i + 1) == '"') {
                field += '"';
                ++i;
            } else quoted = !quoted;
        } else if (!quoted && (c == ',' || c == '\n')) {
            row << field;
            field.clear();
            if (c == '\n') {
                rows << row;
                if (rows.size() > maxItems + 1) {
                    error = ExchangeService::tr("一次最多导入 5000 条，请拆分文件。");
                    return {};
                }
                row.clear();
            }
        } else if (quoted || c != '\r') field += c;
    }
    if (quoted) {
        error = ExchangeService::tr("CSV 引号未闭合。");
        return {};
    }
    if (!field.isEmpty() || !row.isEmpty()) rows << (row << field);
    return parseTable(rows, false, error);
}

Entries ExchangeService::importFile(const QString &path, QString &error, bool restore, QList<int> *skippedImages)
{
    error.clear();
    if (skippedImages) skippedImages->clear();
    const QFileInfo file(path);
    const auto ext = file.suffix().toLower();
    if (restore && ext != "json") {
        error = tr("请使用本应用导出的 JSON 备份。");
        return {};
    }
    if (ext == "json" && file.size() > LibraryService::maxBackupBytes) {
        error = tr("备份上限为 10 万条、256 MiB。");
        return {};
    }
    if (ext != "json" && file.size() > 100 * 1024 * 1024) {
        error = tr("文件超过 100 MB，请分批导入。");
        return {};
    }
    Entries entries;
    if (ext == "xlsx") {
        QXlsx::Document book(path);
        const auto range = book.dimension();
        if (!book.load() || !book.currentWorksheet() || range.lastRow() > maxItems + 1 || range.lastColumn() > 128) {
            error = tr("不能读取工作表，最多支持 5000 行数据、128 列。");
            return {};
        }
        QList<QStringList> rows;
        for (int r = 1; r <= range.lastRow(); ++r) {
            QStringList row;
            for (int c = 1; c <= range.lastColumn(); ++c) row << book.read(r, c).toString();
            rows << row;
        }
        entries = parseTable(rows, true, error);
    } else {
        const auto data = ConfigManager::read(path, error);
        if (!error.isEmpty()) return {};
        if (ext == "json") {
            bool backup = false;
            entries = LibraryService::parse(data, error, true, &backup, restore ? nullptr : skippedImages);
            if (!error.isEmpty()) return {};
            if (entries.isEmpty() && skippedImages && !skippedImages->isEmpty()) {
                error = tr("所有词条均含损坏图片，未导入任何内容。");
                return {};
            }
            if (restore && !backup) error = tr("请使用本应用导出的 JSON 备份。");
            else if (backup && (restore || !entries.isEmpty())) return entries;
            else if (!backup && data.size() > 100 * 1024 * 1024) error = tr("文件超过 100 MB，请分批导入。");
        }
        else if (ext == "csv") entries = readCsv(QString::fromUtf8(data), error);
        else if (ext == "yml" || ext == "yaml") {
            try {
                const auto matches = YAML::Load(data.toStdString())["matches"];
                if (matches.IsSequence()) {
                    for (const auto &match : matches) {
                        const auto text = QString::fromStdString(match["replace"].as<std::string>(""));
                        const auto name = QString::fromStdString(match["trigger"].as<std::string>(""));
                        if (!text.trimmed().isEmpty())
                            entries << Entry::read({{"name", name}, {"category", "Espanso"}, {"content", text}});
                    }
                }
            } catch (const YAML::Exception &) {
                error = tr("无法读取 Espanso 的 matches 列表。");
            }
        }
    }
    if (entries.size() > maxItems) error = tr("一次最多导入 5000 条，请拆分文件。");
    if (entries.isEmpty() && error.isEmpty()) error = tr("没有可导入的词条。");
    return error.isEmpty() ? entries : Entries{};
}

bool ExchangeService::exportFile(const Entries &entries, const QString &path, QString &error)
{
    if (!path.endsWith(".xlsx", Qt::CaseInsensitive)) return LibraryService::writeBackup(entries, path, error);

    QXlsx::Document book;
    auto *sheet = book.currentWorksheet();
    QXlsx::Format format;
    format.setFontName("仿宋_GB2312");
    format.setFontSize(16);
    format.setTextWrap(true);
    const QStringList titles{"分类", "名称", "内容"};
    for (int i = 0; i < 3; ++i) sheet->writeString(1, i + 1, titles[i], format);
    book.setColumnWidth(1, 18);
    book.setColumnWidth(2, 30);
    book.setColumnWidth(3, 80);
    int row = 2;
    for (const auto &category : LibraryService::categories(entries)) {
        const int start = row;
        for (const auto &e : entries) {
            if (e.category != category || e.content.trimmed().isEmpty()) continue;
            if (e.content.size() > 32767 || e.name.size() > 32767 || category.size() > 32767) {
                error = tr("词条长度超过 Excel 单元格限制，请使用 JSON 备份。");
                return false;
            }
            // 按字符串写，防止以等号开头的词条被识别为公式。
            if (start == row) sheet->writeString(row, 1, category, format);
            sheet->writeString(row, 2, e.name, format);
            sheet->writeString(row, 3, e.content, format);
            ++row;
        }
        if (row - start > 1) book.mergeCells(QXlsx::CellRange(start, 1, row - 1, 1), format);
    }
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    if (row == 2 || !book.saveAs(&buffer)) {
        error = tr("没有可导出的文本，或工作簿生成失败。");
        return false;
    }
    return ConfigManager::write(path, buffer.data(), error);
}

static QNetworkRequest githubRequest(const QString &resource)
{
    QNetworkRequest request(QUrl(QStringLiteral("https://api.github.com/repos/mxq-lcc/jianyi-paste-qt/") + resource));
    request.setRawHeader("User-Agent", "JianYiOrbitPaste-Qt");
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    return request;
}

void ExchangeService::fetchPresets()
{
    auto *reply = m_network.get(githubRequest("contents/presets.json?ref=main"));
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 3 * 1024 * 1024) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        QString error;
        Entries entries;
        if (reply->error() != QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
            || obj["name"] != "presets.json" || obj["encoding"] != "base64") {
            error = tr("无法获取 GitHub 预置库，请检查网络后重试。");
        } else {
            entries = LibraryService::parse(QByteArray::fromBase64(obj["content"].toString().toLatin1()), error, true);
            if (entries.isEmpty()) error = tr("远程预置库为空或格式错误。");
        }
        emit received(entries, error);
    });
}

bool ExchangeService::newerQtPackage(const QJsonObject &release, const QString &current)
{
    auto version = release["tag_name"].toString();
    if (version.startsWith('v')) version.remove(0, 1);
    qsizetype suffix = 0;
    const auto number = QVersionNumber::fromString(version, &suffix);
    if (number.isNull() || suffix != version.size() || number <= QVersionNumber::fromString(current)) return false;
    // 旧发行版中的 Tauri 安装器不适用于 Qt 应用。
    const auto expected = "JianYiOrbitPaste-" + version + "-windows-x64.zip";
    for (const auto &asset : release["assets"].toArray())
        if (asset.toObject()["name"].toString() == expected) return true;
    return false;
}

void ExchangeService::checkRelease()
{
    auto *reply = m_network.get(githubRequest("releases/latest"));
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 2 * 1024 * 1024) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto release = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError || !release["tag_name"].isString()
            || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            emit releaseChecked(tr("无法检查版本，请稍后重试。"), false);
            return;
        }
        const bool newer = newerQtPackage(release, QCoreApplication::applicationVersion());
        emit releaseChecked(newer ? tr("发现 Qt 新版本 %1").arg(release["tag_name"].toString())
                                  : tr("未发现更新的 Qt 发布包。"), newer);
    });
}

} // namespace jy
