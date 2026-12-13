#include "terminalview.h"

#include <QAccessible>
#include <QClipboard>
#include <QCursor>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int inset = 14;

bool precedes(QPoint a, QPoint b)
{
    return a.y() == b.y() ? a.x() < b.x() : a.y() < b.y();
}

VTermKey terminalKey(int key)
{
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return VTERM_KEY_ENTER;
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        return VTERM_KEY_TAB;
    case Qt::Key_Backspace:
        return VTERM_KEY_BACKSPACE;
    case Qt::Key_Escape:
        return VTERM_KEY_ESCAPE;
    case Qt::Key_Up:
        return VTERM_KEY_UP;
    case Qt::Key_Down:
        return VTERM_KEY_DOWN;
    case Qt::Key_Left:
        return VTERM_KEY_LEFT;
    case Qt::Key_Right:
        return VTERM_KEY_RIGHT;
    case Qt::Key_Home:
        return VTERM_KEY_HOME;
    case Qt::Key_End:
        return VTERM_KEY_END;
    case Qt::Key_PageUp:
        return VTERM_KEY_PAGEUP;
    case Qt::Key_PageDown:
        return VTERM_KEY_PAGEDOWN;
    case Qt::Key_Insert:
        return VTERM_KEY_INS;
    case Qt::Key_Delete:
        return VTERM_KEY_DEL;
    default:
        return key >= Qt::Key_F1 && key <= Qt::Key_F35
                   ? static_cast<VTermKey>(VTERM_KEY_FUNCTION(key - Qt::Key_F1 + 1))
                   : VTERM_KEY_NONE;
    }
}
} // namespace

TerminalView::TerminalView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    auto face = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    face.setPixelSize(14);
    setFont(face);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::IBeamCursor);
    setActiveFocusOnTab(true);
    setFlag(ItemAcceptsInputMethod, true);
    setClip(true);
    connect(this, &QQuickItem::activeFocusChanged, this, &QQuickItem::update);
}

void TerminalView::setFont(const QFont &font)
{
    if (font == m_font && m_advance > 0)
        return;
    m_font = font;
    const QFontMetricsF metrics(m_font);
    m_advance = metrics.horizontalAdvance(u'M');
    m_lineHeight = std::ceil(metrics.height()) + 2;
    m_baseline = metrics.ascent() + 1;
    fit();
    update();
    emit fontChanged();
}

void TerminalView::setSession(ShellSession *session)
{
    if (session == m_session)
        return;
    if (m_session)
        disconnect(m_session, nullptr, this, nullptr);
    m_session = session;
    m_offset = 0;
    setSelection(false);
    m_linesPushed = session ? session->linesPushed() : 0;
    if (session) {
        connect(session, &ShellSession::screenChanged, this, &TerminalView::refresh);
        connect(session, &ShellSession::stateChanged, this, &QQuickItem::update);
        connect(session, &ShellSession::cleared, this, [this] {
            m_offset = 0;
            m_linesPushed = 0;
            setSelection(false);
        });
        fit();
    }
    update();
    emit sessionChanged();
}

void TerminalView::geometryChange(const QRectF &geometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(geometry, oldGeometry);
    fit();
}

void TerminalView::fit()
{
    if (m_session && width() > 2 * inset && height() > 2 * inset)
        m_session->resize(
            {int((width() - 2 * inset) / m_advance), int((height() - 2 * inset) / m_lineHeight)});
}

void TerminalView::refresh()
{
    const int pushed = int(m_session->linesPushed() - m_linesPushed);
    m_linesPushed = m_session->linesPushed();
    if (m_selection) {
        m_anchor.ry() -= pushed;
        m_end.ry() -= pushed;
        if (std::min(m_anchor.y(), m_end.y()) < -m_session->historySize())
            setSelection(false);
    }
    scroll(m_offset ? pushed : 0);
}

void TerminalView::scroll(int rows)
{
    m_offset = std::clamp(m_offset + rows, 0, m_session->historySize());
    update();
    if (QAccessible::isActive())
        emit visibleTextChanged();
}

void TerminalView::setSelection(bool selected)
{
    if (m_selection != selected) {
        m_selection = selected;
        emit selectionChanged();
    }
}

bool TerminalView::selected(QPoint cell) const
{
    if (!m_selection)
        return false;
    const auto [first, last] = std::minmax(m_anchor, m_end, precedes);
    return !precedes(cell, first) && !precedes(last, cell);
}

void TerminalView::paint(QPainter *painter)
{
    if (!m_session || m_session->state() == ShellSession::Idle)
        return;
    painter->setRenderHint(QPainter::TextAntialiasing);
    const auto cursor = m_session->cursor();
    const bool showCursor = hasActiveFocus() && m_session->state() == ShellSession::Active &&
                            m_session->cursorVisible();
    for (int y = 0; y < m_session->size().height(); ++y) {
        const int row = y - m_offset;
        for (int x = 0; x < m_session->size().width(); ++x) {
            const auto cell = m_session->cell(row, x);
            if (cell.width == 0 || cell.chars[0] == 0xffffffffu)
                continue;
            const bool cursorHere = showCursor && row == cursor.row && x == cursor.col;
            const bool highlight = selected({x, row});
            const bool reverse = cell.attrs.reverse != cursorHere;
            const auto background = reverse ? cell.fg : cell.bg;
            const QRectF bounds(inset + x * m_advance,
                                inset + y * m_lineHeight,
                                m_advance * cell.width,
                                m_lineHeight);
            if (highlight)
                painter->fillRect(bounds, QColor(65, 85, 120));
            else if (!VTERM_COLOR_IS_DEFAULT_BG(&background))
                painter->fillRect(bounds, m_session->color(background));
            if (!cell.chars[0] || cell.attrs.conceal)
                continue;
            QFont face = m_font;
            face.setBold(cell.attrs.bold);
            face.setItalic(cell.attrs.italic);
            face.setUnderline(cell.attrs.underline);
            face.setStrikeOut(cell.attrs.strike);
            painter->setFont(face);
            painter->setPen(m_session->color(reverse ? cell.bg : cell.fg));
            painter->drawText(bounds.topLeft() + QPointF(0, m_baseline), ShellSession::text(cell));
        }
    }
}

QPoint TerminalView::position(QPointF pixel) const
{
    return {std::clamp(
                int(std::floor((pixel.x() - inset) / m_advance)), 0, m_session->size().width() - 1),
            std::clamp(int(std::floor((pixel.y() - inset) / m_lineHeight)),
                       0,
                       m_session->size().height() - 1) -
                m_offset};
}

void TerminalView::mousePressEvent(QMouseEvent *event)
{
    if (!m_session)
        return;
    forceActiveFocus(Qt::MouseFocusReason);
    m_anchor = m_end = position(event->position());
    setSelection(false);
    update();
    event->accept();
}

void TerminalView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_session && event->buttons().testFlag(Qt::LeftButton)) {
        m_end = position(event->position());
        setSelection(m_end != m_anchor);
        update();
    }
}

void TerminalView::wheelEvent(QWheelEvent *event)
{
    if (!m_session)
        return;
    m_wheelRemainder += event->pixelDelta().isNull() ? event->angleDelta().y() / 40.0
                                                     : event->pixelDelta().y() / m_lineHeight;
    const int rows = int(m_wheelRemainder);
    m_wheelRemainder -= rows;
    scroll(rows);
    event->accept();
}

QString TerminalView::rangeText(QPoint first, QPoint last) const
{
    QStringList lines;
    for (int y = first.y(); y <= last.y(); ++y) {
        QString line;
        qsizetype length = 0;
        const int end = y == last.y() ? last.x() : m_session->size().width() - 1;
        for (int x = y == first.y() ? first.x() : 0; x <= end; ++x) {
            const auto cell = m_session->cell(y, x);
            if (cell.chars[0] == 0xffffffffu)
                continue;
            if (cell.chars[0]) {
                line += ShellSession::text(cell);
                length = line.size();
            } else {
                line += u' ';
            }
        }
        lines.append(line.left(length));
    }
    return lines.join(u'\n');
}

QString TerminalView::visibleText() const
{
    if (!m_session || m_session->state() == ShellSession::Idle)
        return {};
    return rangeText({0, -m_offset},
                     {m_session->size().width() - 1, m_session->size().height() - m_offset - 1});
}

void TerminalView::copySelection() const
{
    if (m_session && m_selection) {
        const auto [first, last] = std::minmax(m_anchor, m_end, precedes);
        QGuiApplication::clipboard()->setText(rangeText(first, last));
    }
}

void TerminalView::pasteClipboard()
{
    if (m_session && m_session->state() == ShellSession::Active) {
        scroll(-m_offset);
        m_session->paste(QGuiApplication::clipboard()->text());
    }
}

void TerminalView::clearScreen()
{
    if (m_session && m_session->state() == ShellSession::Active) {
        setSelection(false);
        scroll(-m_offset);
        m_session->type(QStringLiteral("l"), VTERM_MOD_CTRL);
    }
}

bool TerminalView::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride && m_session) {
        auto *key = static_cast<QKeyEvent *>(event);
#ifdef Q_OS_MACOS
        if (key->modifiers().testFlag(Qt::ControlModifier) && !key->matches(QKeySequence::Copy) &&
            !key->matches(QKeySequence::Paste))
            return QQuickPaintedItem::event(event);
#endif
        if (key->key() != Qt::Key_Tab && key->key() != Qt::Key_Backtab &&
            (m_session->state() == ShellSession::Active || key->matches(QKeySequence::Copy))) {
            event->accept();
            return true;
        }
    }
    return QQuickPaintedItem::event(event);
}

bool TerminalView::handleShortcut(const QKeyEvent &event)
{
    const auto mods = event.modifiers();
    const int k = event.key();
#ifdef Q_OS_MACOS
    const bool copyShortcut = event.matches(QKeySequence::Copy);
    const bool pasteShortcut = event.matches(QKeySequence::Paste);
#else
    const bool clipboard = mods == (Qt::ControlModifier | Qt::ShiftModifier);
    const bool copyShortcut = clipboard && k == Qt::Key_C;
    const bool pasteShortcut = clipboard && k == Qt::Key_V;
#endif
    if (copyShortcut) {
        copySelection();
        return true;
    }
    if (pasteShortcut || (k == Qt::Key_Insert && mods == Qt::ShiftModifier)) {
        pasteClipboard();
        return true;
    }
    if (mods == Qt::ShiftModifier && !m_session->alternate() &&
        (k == Qt::Key_PageUp || k == Qt::Key_PageDown)) {
        scroll((k == Qt::Key_PageUp ? 1 : -1) * m_session->size().height());
        return true;
    }
    if ((k == Qt::Key_Tab || k == Qt::Key_Backtab) && mods.testFlag(Qt::ControlModifier)) {
        const bool forwards = k != Qt::Key_Backtab && !mods.testFlag(Qt::ShiftModifier);
        nextItemInFocusChain(forwards)->forceActiveFocus(forwards ? Qt::TabFocusReason
                                                                  : Qt::BacktabFocusReason);
        return true;
    }
    return false;
}

void TerminalView::keyPressEvent(QKeyEvent *event)
{
    if (!m_session) {
        event->ignore();
        return;
    }
    if (handleShortcut(*event))
        return;
    const auto mods = event->modifiers();
    const int k = event->key();
#ifdef Q_OS_MACOS
    const auto control = Qt::MetaModifier; // physical Control, distinct from Command
    if (mods.testFlag(Qt::ControlModifier)) {
        event->ignore();
        return;
    }
#else
    const auto control = Qt::ControlModifier;
#endif
    if (m_session->state() != ShellSession::Active) {
        event->ignore();
        return;
    }
    const auto terminalMods =
        static_cast<VTermModifier>((mods.testFlag(control) ? VTERM_MOD_CTRL : 0) |
                                   (mods.testFlag(Qt::AltModifier) ? VTERM_MOD_ALT : 0) |
                                   (mods.testFlag(Qt::ShiftModifier) ? VTERM_MOD_SHIFT : 0));
    setSelection(false);
    scroll(-m_offset);
    const auto key = terminalKey(k);
    if (key != VTERM_KEY_NONE) {
        m_session->key(key, terminalMods);
    } else if (mods.testFlag(control) && k >= Qt::Key_Space && k <= Qt::Key_AsciiTilde) {
        m_session->type(QString(QChar(k).toLower()), terminalMods);
    } else if (!event->text().isEmpty()) {
        // The keyboard layout has already applied Shift and composed Unicode.
        m_session->type(event->text(), static_cast<VTermModifier>(terminalMods & ~VTERM_MOD_SHIFT));
    } else {
        event->ignore();
    }
}

void TerminalView::inputMethodEvent(QInputMethodEvent *event)
{
    if (m_session && !event->commitString().isEmpty()) {
        scroll(-m_offset);
        m_session->type(event->commitString());
        event->accept();
    }
}

QVariant TerminalView::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (m_session && query == Qt::ImCursorRectangle) {
        const auto pos = m_session->cursor();
        return QRectF(inset + pos.col * m_advance,
                      inset + (pos.row + m_offset) * m_lineHeight,
                      m_advance,
                      m_lineHeight);
    }
    return QQuickPaintedItem::inputMethodQuery(query);
}
