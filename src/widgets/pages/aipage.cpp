#include "widgets/pages/aipage.h"
#include "managers/orbitmanager.h"
#include "widgets/ui.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>

namespace jy {

AiPage::AiPage(OrbitManager *manager) : m_manager(manager)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto *inputTitle = ui::heading(tr("AI 判断"));
    auto *settings = ui::button(tr("AI 设置"), "quiet", "settings");
    inputTitle->addWidget(settings);
    auto *close = ui::button(tr("×"), "windowCloseButton");
    close->setToolTip(tr("收起  Esc"));
    close->setAccessibleName(tr("收起"));
    close->setFixedSize(30, 30);
    inputTitle->addWidget(close);
    connect(close, &QPushButton::clicked, this, [this] { window()->hide(); });
    layout->addLayout(inputTitle);
    m_input = new QPlainTextEdit;
    m_input->setObjectName("aiInput");
    m_input->setPlaceholderText(tr("粘贴原文，例如邮件或对话。点击分析后，原文将发送至所选模型。"));
    layout->addWidget(m_input, 2);
    auto *row = new QHBoxLayout;
    m_hint = ui::label({}, "muted");
    m_hint->setWordWrap(true);
    row->addWidget(m_hint, 1);
    auto *clear = ui::button(tr("清空"));
    row->addWidget(clear);
    m_analyze = ui::button(tr("分析方向"), "primary", "ai");
    m_analyze->setObjectName("analyze");
    row->addWidget(m_analyze);
    layout->addLayout(row);
    m_choices = new QHBoxLayout;
    m_choices->setSpacing(5);
    layout->addLayout(m_choices);
    auto *outputTitle = new QHBoxLayout;
    outputTitle->addWidget(ui::label(tr("生成结果"), "section"));
    outputTitle->addStretch();
    m_copy = ui::button(tr("复制结果"), {}, "copy");
    m_copy->setObjectName("copyResult");
    m_copy->setEnabled(false);
    outputTitle->addWidget(m_copy);
    layout->addLayout(outputTitle);
    m_result = new QPlainTextEdit;
    m_result->setObjectName("aiResult");
    m_result->setReadOnly(true);
    m_result->setPlaceholderText(tr("选择一个方向后，生成的正文会显示在这里。"));
    layout->addWidget(m_result, 3);
    connect(settings, &QPushButton::clicked, this, [this] { emit m_manager->manageRequested(5); });
    connect(clear, &QPushButton::clicked, this, [this] { m_service.cancel(); m_input->clear(); });
    connect(m_analyze, &QPushButton::clicked, this, [this] {
        if (busy()) m_service.cancel();
        else start();
    });
    connect(m_input, &QPlainTextEdit::textChanged, this, &AiPage::resetDirections);
    connect(m_copy, &QPushButton::clicked, this, [this] {
        Entry entry;
        entry.content = m_result->toPlainText();
        m_hint->setText(m_manager->copy(entry) ? tr("已复制结果") : tr("复制失败，请重试"));
    });
    connect(&m_service, &ModelService::finished, this, &AiPage::finish);
    resetDirections();
}

void AiPage::focusInput()
{
    m_input->setFocus();
    if (!busy() && m_result->toPlainText().isEmpty() && m_choices->isEmpty()) resetDirections();
}

void AiPage::resetDirections()
{
    while (auto *item = m_choices->takeAt(0)) {
        item->widget()->deleteLater();
        delete item;
    }
    m_result->clear();
    m_copy->setEnabled(false);
    m_hint->setText(m_manager->options().enabled ? tr("根据原文推荐处理方向") : tr("请先在 AI 设置中启用模型"));
}

void AiPage::start(const QString &direction)
{
    if (busy()) return;
    if (direction.isEmpty()) resetDirections();
    m_result->clear();
    m_copy->setEnabled(false);
    m_input->setReadOnly(true);
    m_analyze->setText(tr("取消请求"));
    m_hint->setText(direction.isEmpty() ? tr("正在分析原文…") : tr("正在生成…"));
    for (int i = 0; i < m_choices->count(); ++i) m_choices->itemAt(i)->widget()->setEnabled(false);
    m_service.request(direction.isEmpty() ? ModelService::Analyze : ModelService::Generate,
                      m_manager->options(), m_input->toPlainText(), direction);
}

void AiPage::finish(ModelService::Operation action, const QString &text,
                    const QStringList &directions, const QString &error)
{
    m_input->setReadOnly(false);
    m_analyze->setText(tr("分析方向"));
    for (int i = 0; i < m_choices->count(); ++i) m_choices->itemAt(i)->widget()->setEnabled(true);
    if (!error.isEmpty()) {
        m_hint->setText(error);
        return;
    }
    if (action == ModelService::Analyze) {
        m_hint->setText(tr("选择方向，生成正文"));
        for (const auto &direction : directions) {
            auto *choice = ui::button(direction.left(6));
            choice->setToolTip(direction);
            choice->setAccessibleName(direction);
            choice->setCheckable(true);
            choice->setAutoExclusive(true);
            choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            m_choices->addWidget(choice, 1);
            connect(choice, &QPushButton::clicked, this, [this, direction] { start(direction); });
        }
    } else {
        m_hint->setText(tr("已生成，可选择其他方向重试"));
        m_result->setPlainText(text);
        m_copy->setEnabled(true);
    }
}

AiSettingsPage::AiSettingsPage(OrbitManager *manager)
{
    const auto opts = manager->options();
    auto *layout = ui::page(this);
    auto *top = ui::heading(tr("AI 设置"));
    auto *open = ui::button(tr("打开 AI 判断"), {}, "ai");
    top->addWidget(open);
    layout->addLayout(top);
    auto *body = ui::scrollBody(layout);
    auto *panel = ui::panel(body, tr("模型服务"));
    auto *enabled = new QCheckBox(tr("启用 AI 判断"));
    enabled->setChecked(opts.enabled);
    panel->addWidget(enabled);
    auto *form = new QFormLayout;
    form->setSpacing(14);
    auto *url = new QLineEdit(opts.url);
    url->setPlaceholderText(tr("例如 https://api.deepseek.com/v1"));
    auto *key = new QLineEdit(opts.key);
    key->setEchoMode(QLineEdit::Password);
    key->setPlaceholderText(tr("Windows 使用当前账户加密保存"));
    auto *model = new QComboBox;
    model->setEditable(true);
    model->setEditText(opts.model);
    auto *models = ui::button(tr("获取模型"));
    auto *row = new QHBoxLayout;
    row->addWidget(model, 1);
    row->addWidget(models);
    auto *seconds = new QSpinBox;
    seconds->setRange(5, 300);
    seconds->setValue(opts.timeout);
    seconds->setSuffix(tr(" 秒"));
    form->addRow(tr("接口地址"), url);
    form->addRow(tr("API 密钥"), key);
    form->addRow(tr("模型名称"), row);
    form->addRow(tr("请求超时"), seconds);
    panel->addLayout(form);
    auto *help = ui::label(tr("支持 OpenAI 兼容接口和智谱 Responses。只有主动获取模型、测试或提交原文时才会调用接口。更换接口地址后请重新填写密钥。"), "muted");
    help->setWordWrap(true);
    panel->addWidget(help);
    auto *footer = new QHBoxLayout;
    auto *status = ui::label({}, "notice");
    status->setWordWrap(true);
    footer->addWidget(status, 1);
    auto *test = ui::button(tr("测试连接"));
    auto *save = ui::button(tr("保存设置"), "primary");
    footer->addWidget(test);
    footer->addWidget(save);
    panel->addLayout(footer);
    body->addStretch();
    const auto options = [=] {
        return ModelOptions{url->text().trimmed(), model->currentText().trimmed(), key->text().trimmed(),
                            seconds->value(), enabled->isChecked()};
    };
    connect(open, &QPushButton::clicked, this, [manager] { emit manager->quickRequested(2); });
    connect(url, &QLineEdit::textEdited, key, &QLineEdit::clear);
    connect(save, &QPushButton::clicked, this, [=] {
        status->setText(manager->saveModel(options()) ? tr("设置已保存") : tr("未能保存"));
    });
    const auto call = [=, this](ModelService::Operation action) {
        models->setEnabled(false);
        test->setEnabled(false);
        status->setText(tr("正在连接…"));
        m_service.request(action, options());
    };
    connect(models, &QPushButton::clicked, this, [call] { call(ModelService::Models); });
    connect(test, &QPushButton::clicked, this, [call] { call(ModelService::Test); });
    connect(&m_service, &ModelService::finished, this,
            [=](ModelService::Operation op, const QString &, const QStringList &ids, const QString &error) {
        test->setEnabled(true);
        models->setEnabled(true);
        status->setText(error.isEmpty() ? tr("连接成功") : error);
        if (error.isEmpty() && op == ModelService::Models) {
            const auto current = model->currentText();
            model->clear();
            model->addItems(ids);
            if (ids.contains(current)) model->setCurrentText(current);
            status->setText(tr("已获取 %1 个模型").arg(ids.size()));
        }
    });
}

} // namespace jy
