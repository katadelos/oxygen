#ifndef OXYGEN_SHELLSESSION_H
#define OXYGEN_SHELLSESSION_H

#include "devices/shellchannel.h"

#include <QColor>
#include <QObject>

#include <QtQmlIntegration/qqmlintegration.h>
#include <deque>
#include <memory>
#include <vector>
#include <vterm.h>

// The terminal screen belongs to the connection, independent of the visible page.
class ShellSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the device connection")
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool available READ available NOTIFY peerChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
  public:
    enum State {
        Idle,
        Opening,
        Active,
        Closed
    };
    Q_ENUM(State)
    explicit ShellSession(QObject *parent = nullptr);
    ~ShellSession() override;

    State state() const { return m_state; }

    bool available() const { return !m_peer.isEmpty(); }

    QString message() const { return m_message; }

    void setPeer(const QString &peer);
    Q_INVOKABLE void open();
    Q_INVOKABLE void close();

    void resize(QSize size);

    QSize size() const { return m_size; }

    int historySize() const { return m_alternate ? 0 : static_cast<int>(m_history.size()); }

    qint64 linesPushed() const { return m_linesPushed; }

    bool alternate() const { return m_alternate; }

    bool cursorVisible() const { return m_cursorVisible; }

    VTermPos cursor() const;
    VTermScreenCell cell(int row, int column) const;
    QColor color(VTermColor value) const;
    static QString text(const VTermScreenCell &cell);
    void key(VTermKey key, VTermModifier modifiers);
    void type(const QString &text, VTermModifier modifiers = VTERM_MOD_NONE);
    void paste(QString text);

    std::function<void(const QString &, std::shared_ptr<ShellChannel>)> startChannel;
  signals:
    void stateChanged();
    void peerChanged();
    void screenChanged();
    void cleared();

  private:
    void resetScreen();
    void drain();
    void end(QString message);
    void flushInput();
    void inputWarning(bool full);
    QSize m_size{80, 24};
    QString m_peer, m_message;
    State m_state = Idle;
    quint64 m_generation = 0;
    std::shared_ptr<ShellChannel> m_channel;
    std::unique_ptr<VTerm, decltype(&vterm_free)> m_vt{nullptr, vterm_free};
    VTermScreen *m_screen = nullptr;
    std::deque<std::vector<VTermScreenCell>> m_history;
    qint64 m_linesPushed = 0;
    bool m_cursorVisible = true, m_alternate = false;
    QByteArray m_encoded;
};
#endif
