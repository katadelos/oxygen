#ifndef OXYGEN_TERMINALVIEW_H
#define OXYGEN_TERMINALVIEW_H

#include "shellsession.h"

#include <QFont>
#include <QPointer>
#include <QQuickPaintedItem>

class TerminalView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ShellSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(QFont font READ font WRITE setFont NOTIFY fontChanged)
    Q_PROPERTY(QString visibleText READ visibleText NOTIFY visibleTextChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
  public:
    explicit TerminalView(QQuickItem *parent = nullptr);

    ShellSession *session() const { return m_session; }

    void setSession(ShellSession *session);

    const QFont &font() const { return m_font; }

    void setFont(const QFont &font);
    QString visibleText() const;

    bool hasSelection() const { return m_selection; }

    Q_INVOKABLE void copySelection() const;
    Q_INVOKABLE void pasteClipboard();
    Q_INVOKABLE void clearScreen();
    void paint(QPainter *painter) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
  signals:
    void sessionChanged();
    void fontChanged();
    void visibleTextChanged();
    void selectionChanged();

  protected:
    void geometryChange(const QRectF &geometry, const QRectF &oldGeometry) override;
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

  private:
    bool handleShortcut(const QKeyEvent &event);
    void fit();
    void refresh();
    void scroll(int rows);
    void setSelection(bool selected);
    QPoint position(QPointF pixel) const;
    bool selected(QPoint cell) const;
    QString rangeText(QPoint first, QPoint last) const;
    QPointer<ShellSession> m_session;
    QFont m_font;
    qreal m_advance = 0, m_lineHeight = 0, m_baseline = 0;
    int m_offset = 0;
    qreal m_wheelRemainder = 0;
    qint64 m_linesPushed = 0;
    QPoint m_anchor, m_end;
    bool m_selection = false;
};
#endif
