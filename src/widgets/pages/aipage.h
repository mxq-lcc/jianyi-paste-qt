#pragma once

#include "services/modelservice.h"
#include <QWidget>

class QPlainTextEdit;
class QHBoxLayout;
class QLabel;
class QPushButton;

namespace jy {
class OrbitManager;

class AiPage final : public QWidget {
    Q_OBJECT
public:
    explicit AiPage(OrbitManager *manager);
    bool busy() const { return m_service.busy(); }
    void focusInput();

private:
    void start(const QString &direction = {});
    void resetDirections();
    void finish(ModelService::Operation action, const QString &text,
                const QStringList &directions, const QString &error);
    OrbitManager *m_manager;
    ModelService m_service;
    QPlainTextEdit *m_input, *m_result;
    QPushButton *m_analyze, *m_copy;
    QLabel *m_hint;
    QHBoxLayout *m_choices;
};

class AiSettingsPage final : public QWidget {
    Q_OBJECT
public:
    explicit AiSettingsPage(OrbitManager *manager);

private:
    ModelService m_service;
};

} // namespace jy
