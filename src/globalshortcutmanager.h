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
struct ShortcutBinding {
    QString id;       // matches ShortcutDef::id
    QString key;
    bool    global;
};
class GlobalShortcutManager : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT
public:
    static const QList<ShortcutDef> &definitions();

    static QList<ShortcutBinding> loadBindings();
    static void saveBindings(const QList<ShortcutBinding> &bindings);

    explicit GlobalShortcutManager(QObject *parent = nullptr);
    ~GlobalShortcutManager() override;

    void reload();

signals:
    void activated(const QString &id);

protected:
    bool nativeEventFilter(const QByteArray &eventType,
                           void *message, qintptr *result) override;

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
