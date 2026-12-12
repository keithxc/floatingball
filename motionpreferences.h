#pragma once

#include <QObject>
#include <QString>

class QComboBox;
class QWidget;

// Application-thread API. Preview never writes settings. The Settings owner
// persists accessibility/motion, then calls clearPreview() on Save or Cancel.
class MotionPreferences final : public QObject
{
    Q_OBJECT
public:
    static bool reduced();
    static QComboBox *createPicker(QWidget *parent);
    static void setPreview(const QString &token);
    static void clearPreview();
    static MotionPreferences *instance();

signals:
    void changed();

private:
    explicit MotionPreferences(QObject *parent);
    bool eventFilter(QObject *object, QEvent *event) override;
    void readSaved();
    void refreshSystem();
    void resolve();

    QString m_saved;
    QString m_preview;
    bool m_systemReduced = false;
    bool m_reduced = false;
};
