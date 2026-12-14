#pragma once

#include <QWidget>

class QLabel;
namespace jy {
class OrbitManager;

class ExchangePage final : public QWidget {
    Q_OBJECT
public:
    explicit ExchangePage(OrbitManager *manager);

private:
    void importEntries(bool restore = false);
    void exportEntries(bool excel);

    OrbitManager *m_manager;
    QLabel *m_feedback;
};

} // namespace jy
