#pragma once
#include <QObject>
#include <QAbstractNativeEventFilter>
#include <QKeySequence>
#include <QShortcut>
#include <QString>
#include <QList>

struct ShortcutDef {
    QString id;
    QString displayName;
    QString defaultKey;
    bool    defaultGlobal;
};

class GlobalShortcutManager : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT
public:
    static const QList<ShortcutDef> &definitions();

    explicit GlobalShortcutManager(QObject *parent = nullptr);
    ~GlobalShortcutManager() override;

    void reload();

signals:
    void activated(const QString &id);

protected:
    bool nativeEventFilter(const QByteArray &eventType,
                           void *message, long *result) override;

private:
    struct Grab {
        QString  id;
        int      keycode;
        unsigned modifiers;
    };

    void ungrabAll();
    void grabAll();

    QList<Grab>      m_grabs;
    QList<QShortcut*> m_localShortcuts;
};
