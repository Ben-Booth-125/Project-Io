// net_play.cpp — the networked game inside the app (BL-1879). See net_play.hpp.

#include "net_play.hpp"
#include "save_game.hpp"
#include "world/world_save.hpp"

#include "sim_loop.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <cctype>
#include <cmath>
#include <cstdio>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <ifaddrs.h>
#  include <netinet/in.h>
#  include <arpa/inet.h>
#endif

namespace net
{

namespace
{
constexpr char k_code_alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"; // Crockford base32

int code_digit(char c)
{
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    for (int i = 0; i < 32; ++i)
        if (k_code_alphabet[i] == c)
            return i;
    return -1;
}

bool parse_ipv4(const std::string& s, std::array<std::uint8_t, 4>& out)
{
    std::array<std::uint8_t, 4> v{};
    std::size_t i = 0;
    for (int part = 0; part < 4; ++part)
    {
        if (i >= s.size() || !std::isdigit(static_cast<unsigned char>(s[i])))
            return false;
        int n = 0, digits = 0;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])))
        {
            n = n * 10 + (s[i] - '0');
            if (++digits > 3 || n > 255)
                return false;
            ++i;
        }
        v[static_cast<std::size_t>(part)] = static_cast<std::uint8_t>(n);
        if (part < 3)
        {
            if (i >= s.size() || s[i] != '.')
                return false;
            ++i;
        }
    }
    if (i != s.size())
        return false;
    out = v;
    return true;
}
} // namespace

std::string encode_join_code(const std::string& ipv4, std::uint16_t port)
{
    std::array<std::uint8_t, 4> a{};
    if (!parse_ipv4(ipv4, a))
        return {};
    // 48 bits: the address then the port, as ten 5-bit digits (two spare bits, zero).
    std::uint64_t v = (static_cast<std::uint64_t>(a[0]) << 40) | (static_cast<std::uint64_t>(a[1]) << 32)
                    | (static_cast<std::uint64_t>(a[2]) << 24) | (static_cast<std::uint64_t>(a[3]) << 16)
                    | port;
    std::string code(10, '0');
    for (int i = 9; i >= 0; --i)
    {
        code[static_cast<std::size_t>(i)] = k_code_alphabet[v & 31u];
        v >>= 5;
    }
    return code;
}

bool parse_join_target(const std::string& raw, std::string& host, std::uint16_t& port)
{
    std::string text;
    for (const char c : raw)
        if (!std::isspace(static_cast<unsigned char>(c)) && c != '-')
            text.push_back(c);
    if (text.empty())
        return false;
    // A join code: exactly ten base32 digits and no dot or colon.
    if (text.size() == 10 && text.find('.') == std::string::npos && text.find(':') == std::string::npos)
    {
        std::uint64_t v = 0;
        bool ok = true;
        for (const char c : text)
        {
            const int d = code_digit(c);
            if (d < 0) { ok = false; break; }
            v = (v << 5) | static_cast<std::uint64_t>(d);
        }
        if (ok && (v >> 48) == 0)
        {
            const std::uint16_t p = static_cast<std::uint16_t>(v & 0xFFFFu);
            if (p == 0)
                return false;
            char buf[32];
            std::snprintf(buf, sizeof buf, "%u.%u.%u.%u", static_cast<unsigned>((v >> 40) & 0xFF),
                          static_cast<unsigned>((v >> 32) & 0xFF), static_cast<unsigned>((v >> 24) & 0xFF),
                          static_cast<unsigned>((v >> 16) & 0xFF));
            host = buf;
            port = p;
            return true;
        }
    }
    // host[:port]: a name or dotted address, the port optional (the default).
    std::string h = text;
    std::uint16_t p = k_default_port;
    if (const std::size_t colon = text.rfind(':'); colon != std::string::npos)
    {
        h = text.substr(0, colon);
        const std::string ps = text.substr(colon + 1);
        if (ps.empty() || ps.size() > 5)
            return false;
        unsigned long n = 0;
        for (const char c : ps)
        {
            if (!std::isdigit(static_cast<unsigned char>(c)))
                return false;
            n = n * 10 + static_cast<unsigned long>(c - '0');
        }
        if (n == 0 || n > 65535)
            return false;
        p = static_cast<std::uint16_t>(n);
    }
    if (h.empty() || h.size() > 253)
        return false;
    for (const char c : h)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.')
            return false;
    host = h;
    port = p;
    return true;
}

std::string local_ipv4()
{
#ifdef _WIN32
    // The transport has started Winsock; a UDP "connect" to a public address
    // sends nothing and names the interface the route would use.
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET)
        return {};
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port   = htons(53);
    inet_pton(AF_INET, "192.0.2.1", &to.sin_addr); // TEST-NET-1: never routed, never sent to
    std::string out;
    if (::connect(s, reinterpret_cast<sockaddr*>(&to), sizeof to) == 0)
    {
        sockaddr_in me{};
        int len = sizeof me;
        if (::getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0)
        {
            char buf[INET_ADDRSTRLEN] = {};
            if (inet_ntop(AF_INET, &me.sin_addr, buf, sizeof buf) && std::string(buf) != "0.0.0.0")
                out = buf;
        }
    }
    ::closesocket(s);
    return out;
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0)
        return {};
    std::string out;
    for (ifaddrs* a = list; a && out.empty(); a = a->ifa_next)
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET)
        {
            char buf[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr, buf, sizeof buf);
            if (std::string(buf).rfind("127.", 0) != 0)
                out = buf;
        }
    freeifaddrs(list);
    return out;
#endif
}

namespace
{
build_identity local_identity()
{
    build_identity id;
    id.build_id           = this_build_id();
    id.world_save_version = world_save_version;
    id.save_game_version  = save_game_version;
    return id;
}
} // namespace

std::unique_ptr<net_play> net_play::host(std::uint16_t port, const std::string& bind, entity_id host_nation,
                                         std::vector<entity_id> seat_pool, std::string* err)
{
    std::unique_ptr<transport> t = transport::listen(bind, port, 8, err);
    if (!t)
        return nullptr;
    host_config cfg;
    cfg.id          = local_identity();
    cfg.host_nation = host_nation;
    cfg.seat_pool   = std::move(seat_pool);
    {
        // NR-1410: the rejoin tokens' seed, from the OS. Host-side only, never world state.
        std::random_device rd;
        cfg.token_seed = (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
    }
    std::unique_ptr<net_play> p(new net_play());
    p->m_role        = role::host;
    p->m_t           = std::move(t);
    p->m_hs          = std::make_unique<host_session>(cfg);
    p->m_host_nation = host_nation;
    p->m_port        = port;
    p->m_delay       = cfg.input_delay;
    for (std::uint32_t s = 0; s < cfg.input_delay; ++s)
        p->close_and_send(s);
    p->m_last_step = std::chrono::steady_clock::now();
    return p;
}

std::unique_ptr<net_play> net_play::join(const std::string& host_name, std::uint16_t port,
                                         std::uint32_t timeout_ms, std::string* err)
{
    std::unique_ptr<transport> t = transport::connect(host_name, port, timeout_ms, err);
    if (!t)
        return nullptr;
    std::unique_ptr<net_play> p(new net_play());
    p->m_role = role::client;
    p->m_t    = std::move(t);
    p->m_join_key = host_name + ":" + std::to_string(port);
    const auto known = rejoin_tokens().find(p->m_join_key);
    p->m_cs   = std::make_unique<client_session>(local_identity(),
                                                 known == rejoin_tokens().end() ? 0 : known->second);
    p->m_port = port;
    p->m_heard = clock_t::now();
    p->m_t->send(1, p->m_cs->hello());
    p->m_t->flush();
    return p;
}

std::map<std::string, std::uint64_t>& net_play::rejoin_tokens()
{
    // NR-1410: the tokens this process was given, by host:port, so a player who
    // drops and presses Join again takes their own nation back. Held in memory:
    // a restarted game is a new player to the host.
    static std::map<std::string, std::uint64_t> tokens;
    return tokens;
}

void net_play::remember_token()
{
    if (m_role == role::client && m_cs && m_cs->token() != 0 && !m_join_key.empty())
        rejoin_tokens()[m_join_key] = m_cs->token();
}

void net_play::drop_silent_seats()
{
    // BL-1896 (MULTIPLAYER_PRINCIPLES.md § A dropped seat): a seat the session is
    // waiting on that has acked nothing for k_drop_silence_ms is dropped, and its
    // nation goes to the rival layer at the next set, as a lost connection's does.
    // A client loading a snapshot it was just sent is exempt until it acks the
    // snapshot's first step, at most the grace span.
    const auto now = clock_t::now();
    const std::int64_t need = static_cast<std::int64_t>(m_step) - m_delay;
    std::vector<conn_id> silent;
    for (const auto& [c, s] : m_hs->seats())
    {
        if (!s.welcomed || s.left)
            continue;
        progress& pr = m_progress[c];
        if (pr.acked != s.acked)
        {
            pr.acked = s.acked;
            pr.since = now;
            continue;
        }
        if (s.acked >= need)
        {
            pr.since = now; // not holding anyone up
            continue;
        }
        if (const auto sn = m_snap_sent.find(c); sn != m_snap_sent.end())
        {
            if (s.acked >= static_cast<std::int64_t>(sn->second.first_step))
                m_snap_sent.erase(sn); // loaded and playing: the grace is spent
            else if (now - sn->second.sent < std::chrono::milliseconds(k_snapshot_grace_ms))
                continue;
        }
        if (now - pr.since > std::chrono::milliseconds(k_drop_silence_ms))
            silent.push_back(c);
    }
    for (const conn_id c : silent)
    {
        m_hs->on_disconnect(c);
        m_t->disconnect(c);
        m_progress.erase(c);
        m_snap_sent.erase(c);
        m_ev.notes.push_back("a player stopped answering and was dropped; the AI holds their nation");
    }
    // Rows for connections gone for good.
    for (auto it = m_progress.begin(); it != m_progress.end();)
        it = m_hs->seats().count(it->first) ? std::next(it) : m_progress.erase(it);
}

void net_play::fail(const std::string& why)
{
    if (m_lost)
        return;
    m_lost = true;
    m_why  = why;
    std::fprintf(stderr, "[net] %s\n", why.c_str());
}

void net_play::broadcast(const bytes& b)
{
    for (const auto& [conn, s] : m_hs->seats())
        if (m_hs->streaming(conn))
            m_t->send(conn, b);
    m_t->flush();
}

void net_play::close_and_send(std::uint32_t step)
{
    const bytes b = m_hs->close_step(step, m_clock_target);
    tick_set s;
    if (!decode_tick_set(b.data(), b.size(), s))
    {
        fail("the host's own set did not decode");
        return;
    }
    broadcast(b);
    m_sent.emplace(step, b);
    m_own.emplace(step, std::move(s));
}

bool net_play::next_set(const session_time& clock, tick_set& out)
{
    if (m_lost)
        return false;
    if (m_role == role::client)
    {
        if (m_cs->state() != client_session::phase::playing || m_cs->snapshot_ready())
            return false;
        return m_cs->take_set(m_step, out);
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - m_last_step < std::chrono::milliseconds(k_turn_ms))
        return false;
    if (!m_hs->clients_caught_up(m_step))
        return false;
    // The turn's clock: its wall time at the session's speed, in sim ticks. A
    // long hitch counts as one turn's worth at most, so nobody fast-forwards.
    const double dt = (std::min)(std::chrono::duration<double>(now - m_last_step).count(), 0.25);
    if (clock.effective() > 0)
    {
        m_clock_acc += dt * sim_loop::speed_multiplier(clock.effective()) * sim_loop::sim_ticks_per_day
                     / sim_loop::seconds_per_day_1x;
        const double whole = std::floor(m_clock_acc);
        m_clock_target += static_cast<std::uint64_t>(whole);
        m_clock_acc -= whole;
    }
    else
        m_clock_acc = 0.0;
    close_and_send(m_step + m_delay);
    const auto it = m_own.find(m_step);
    if (it == m_own.end())
    {
        fail("the host has no set for its own step");
        return false;
    }
    out = std::move(it->second);
    m_own.erase(it);
    m_last_step = now;
    return true;
}

void net_play::finish_step(std::uint64_t hash)
{
    if (m_role == role::host)
    {
        m_sent.erase(m_step);
        m_hs->record_hash(m_step, hash);
    }
    else if (m_t && !m_cs->snapshot_pending())
    {
        // Review fix: while a resync's snapshot arrives, the epoch is already the new
        // one and this world the diverged one - an ack would be judged against the
        // host's fresh boundary and flag a second, spurious desync.
        m_t->send(1, encode_ack({m_cs->epoch(), m_step, hash}));
        m_t->flush();
    }
    ++m_step;
}

void net_play::submit(const corp_command& cmd)
{
    if (m_lost)
        return;
    if (m_role == role::host)
        (void)m_hs->submit_local(cmd);
    else
    {
        m_t->send(1, encode_command(cmd));
        m_t->flush();
    }
}

void net_play::host_receive(conn_id c, const bytes& data)
{
    for (const outgoing& o : m_hs->on_message(c, data.data(), data.size()))
    {
        m_t->send(o.conn, o.data);
        if (o.then_disconnect)
            m_t->disconnect(o.conn);
    }
}

void net_play::submit_press(const net_press& p)
{
    if (m_lost)
        return;
    if (m_role == role::host)
        (void)m_hs->submit_local_press(p);
    else
    {
        m_t->send(1, encode_press(p));
        m_t->flush();
    }
}

void net_play::submit_time(const time_command& tc)
{
    if (m_lost)
        return;
    if (m_role == role::host)
        (void)m_hs->submit_local_time(tc);
    else
    {
        m_t->send(1, encode_time(tc));
        m_t->flush();
    }
}

bool net_play::take_snapshot(snapshot_header& h, bytes& snap)
{
    return m_role == role::client && m_cs->take_snapshot(h, snap);
}

void net_play::snapshot_loaded(const snapshot_header& h)
{
    m_step = h.first_step;
    if (h.reason == snap_reason::resync)
        ++m_resyncs;
}

bool net_play::playing() const
{
    return m_role == role::host || m_cs->state() == client_session::phase::playing;
}

entity_id net_play::nation() const
{
    return m_role == role::host ? m_host_nation : m_cs->nation();
}

std::vector<net_play::seat_row> net_play::roster() const
{
    std::vector<seat_row> out;
    if (m_role == role::host)
    {
        out.push_back({m_host_nation, 0, true});
        for (const auto& [conn, s] : m_hs->seats())
            if (s.welcomed && !s.left)
                out.push_back({s.nation, conn, false});
    }
    else
        out.push_back({m_cs->nation(), 0, false});
    return out;
}

std::uint64_t net_play::desyncs() const
{
    return m_role == role::host ? m_hs->desyncs() : static_cast<std::uint64_t>(m_resyncs);
}

} // namespace net
