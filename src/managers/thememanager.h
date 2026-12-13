#pragma once

#include <QObject>
#include <QIcon>

namespace jy {
class ConfigManager;

class ThemeManager final : public QObject {
    Q_OBJECT
public:
    explicit ThemeManager(ConfigManager *config);
    static QIcon icon(const QString &name, const QColor &color = {});
    static bool dark();
signals:
    void changed();

private:
    void apply();
    ConfigManager *m_config;
    QString m_theme;
};

} // namespace jy
