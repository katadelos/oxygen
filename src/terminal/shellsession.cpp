#include "shellsession.h"

#include <algorithm>

ShellSession::ShellSession(QObject *parent) : QObject(parent)
{
}

ShellSession::~ShellSession()
{
    if (m_channel)
        m_channel->stopped = true;
}

void ShellSession::setPeer(const QString &peer)
{
    if (m_peer == peer)
        return;
    if (m_channel)
        end(tr("The Kindle disconnected."));
    m_peer = peer;
    if (!peer.isEmpty()) {
        m_state = Idle;
        m_message.clear();
        emit stateChanged();
    }
    emit peerChanged();
}

void ShellSession::resetScreen()
{
    m_history.clear();
    m_encoded.clear();
    m_cursorVisible = true;
    m_alternate = false;
    m_linesPushed = 0;
    m_vt.reset(vterm_new(m_size.height(), m_size.width()));
    vterm_set_utf8(m_vt.get(), 1);
    m_screen = vterm_obtain_screen(m_vt.get());
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_enable_reflow(m_screen, true);
    VTermColor fg, bg;
    vterm_color_rgb(&fg, 231, 236, 243);
    vterm_color_rgb(&bg, 31, 37, 46);
    vterm_screen_set_default_colors(m_screen, &fg, &bg);
    static const VTermScreenCallbacks callbacks = [] {
        VTermScreenCallbacks cb{};
        cb.settermprop = [](VTermProp prop, VTermValue *value, void *user) {
            auto *self = static_cast<ShellSession *>(user);
            if (prop == VTERM_PROP_ALTSCREEN)
                self->m_alternate = value->boolean;
            if (prop == VTERM_PROP_CURSORVISIBLE)
                self->m_cursorVisible = value->boolean;
            return 1;
        };
        cb.sb_pushline = [](int count, const VTermScreenCell *cells, void *user) {
            auto *self = static_cast<ShellSession *>(user);
            if (self->m_history.size() >= 2000)
                self->m_history.pop_front();
            self->m_history.emplace_back(cells, cells + count);
            ++self->m_linesPushed;
            return 1;
        };
        cb.sb_popline = [](int count, VTermScreenCell *cells, void *user) {
            auto *self = static_cast<ShellSession *>(user);
            if (self->m_history.empty())
                return 0;
            const auto &line = self->m_history.back();
            const auto length = std::min<size_t>(count, line.size());
            std::copy_n(line.begin(), length, cells);
            VTermScreenCell blank{};
            blank.width = 1;
            vterm_state_get_default_colors(
                vterm_obtain_state(self->m_vt.get()), &blank.fg, &blank.bg);
            std::fill(cells + length, cells + count, blank);
            self->m_history.pop_back();
            return 1;
        };
        cb.sb_clear = [](void *user) {
            static_cast<ShellSession *>(user)->m_history.clear();
            return 1;
        };
        return cb;
    }();
    vterm_screen_set_callbacks(m_screen, &callbacks, this);
    vterm_output_set_callback(
        m_vt.get(),
        [](const char *s, size_t n, void *user) {
            static_cast<ShellSession *>(user)->m_encoded.append(s, n);
        },
        this);
    vterm_screen_reset(m_screen, 1);
    emit cleared();
    emit screenChanged();
}

void ShellSession::open()
{
    if (!available() || m_channel || !startChannel)
        return;
    resetScreen();
    m_channel = std::make_shared<ShellChannel>(m_size);
    const auto gen = ++m_generation;
    m_channel->opened = [this, gen] {
        QMetaObject::invokeMethod(
            this,
            [this, gen] {
                if (gen == m_generation) {
                    m_state = Active;
                    emit stateChanged();
                }
            },
            Qt::QueuedConnection);
    };
    m_channel->readable = [this, gen] {
        QMetaObject::invokeMethod(
            this,
            [this, gen] {
                if (gen == m_generation)
                    drain();
            },
            Qt::QueuedConnection);
    };
    m_channel->ended = [this, gen](QString message) {
        QMetaObject::invokeMethod(
            this,
            [this, gen, message] {
                if (gen == m_generation)
                    end(message);
            },
            Qt::QueuedConnection);
    };
    m_state = Opening;
    m_message.clear();
    emit stateChanged();
    startChannel(m_peer, m_channel);
}

void ShellSession::drain()
{
    const auto data = m_channel->takeOutput();
    if (!data.isEmpty()) {
        vterm_input_write(m_vt.get(), data.constData(), data.size());
        vterm_screen_flush_damage(m_screen);
        flushInput(); // replies to terminal queries
        emit screenChanged();
    }
}

void ShellSession::end(QString message)
{
    m_channel->stopped = true;
    drain();
    ++m_generation;
    m_channel.reset();
    m_state = Closed;
    m_message = message.isEmpty() ? tr("Shell closed.") : std::move(message);
    emit stateChanged();
}

void ShellSession::close()
{
    if (m_channel)
        end({});
}

void ShellSession::resize(QSize size)
{
    size = size.expandedTo({2, 2}).boundedTo({512, 256});
    if (size == m_size)
        return;
    m_size = size;
    if (m_screen) {
        vterm_set_size(m_vt.get(), size.height(), size.width());
        vterm_screen_flush_damage(m_screen);
        emit screenChanged();
    }
    if (m_channel)
        m_channel->resize(size);
}

VTermPos ShellSession::cursor() const
{
    VTermPos pos{};
    if (m_vt)
        vterm_state_get_cursorpos(vterm_obtain_state(m_vt.get()), &pos);
    return pos;
}

VTermScreenCell ShellSession::cell(int row, int column) const
{
    VTermScreenCell result{};
    if (column < 0 || column >= m_size.width())
        return result;
    if (row >= 0 && row < m_size.height() && m_screen)
        vterm_screen_get_cell(m_screen, {row, column}, &result);
    else if (row < 0 && row >= -historySize()) {
        const auto &line = m_history[m_history.size() + row];
        if (static_cast<size_t>(column) < line.size())
            result = line[column];
    }
    return result;
}

QColor ShellSession::color(VTermColor value) const
{
    vterm_screen_convert_color_to_rgb(m_screen, &value);
    return QColor(value.rgb.red, value.rgb.green, value.rgb.blue);
}

QString ShellSession::text(const VTermScreenCell &cell)
{
    if (cell.chars[0] == 0xffffffffu)
        return {};
    char32_t chars[VTERM_MAX_CHARS_PER_CELL];
    qsizetype n = 0;
    while (n < VTERM_MAX_CHARS_PER_CELL && cell.chars[n]) {
        chars[n] = cell.chars[n];
        ++n;
    }
    return QString::fromUcs4(chars, n);
}

void ShellSession::inputWarning(bool full)
{
    const auto message = full ? tr("The input buffer is full. Try a smaller paste.") : QString{};
    if (m_state == Active && m_message != message) {
        m_message = message;
        emit stateChanged();
    }
}

void ShellSession::flushInput()
{
    if (!m_encoded.isEmpty()) {
        if (m_channel && !m_channel->stopped)
            inputWarning(!m_channel->send(m_encoded));
        m_encoded.clear();
    }
}

void ShellSession::key(VTermKey key, VTermModifier modifiers)
{
    if (m_state == Active) {
        vterm_keyboard_key(m_vt.get(), key, modifiers);
        flushInput();
    }
}

void ShellSession::type(const QString &text, VTermModifier modifiers)
{
    if (m_state == Active) {
        for (auto ch : text.toUcs4())
            vterm_keyboard_unichar(m_vt.get(), ch, modifiers);
        flushInput();
    }
}

void ShellSession::paste(QString text)
{
    if (m_state != Active || text.isEmpty())
        return;
    text.replace("\r\n", "\n").replace('\n', '\r');
    if (text.size() > ShellChannel::limit || text.toUtf8().size() + 16 > ShellChannel::limit) {
        inputWarning(true);
        return;
    }
    vterm_keyboard_start_paste(m_vt.get());
    m_encoded.append(text.toUtf8());
    vterm_keyboard_end_paste(m_vt.get());
    flushInput();
}
