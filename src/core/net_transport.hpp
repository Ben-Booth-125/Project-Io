#pragma once

// ---------------------------------------------------------------------------
// net_transport — the one seam between Io's netcode and a transport library
// (BL-1877, MP_NETCODE_CORE; NR-1378: ENet)
// ---------------------------------------------------------------------------
// docs/multiplayer/MULTIPLAYER_PRINCIPLES.md § Host-ordered lockstep. The
// session layer (net_session.hpp) speaks in whole MESSAGES over one reliable,
// ordered channel per connection; this interface is the whole of what it needs
// from the wire: listen, connect, send, poll, disconnect. Only net_transport.cpp
// includes <enet/enet.h>, so a later swap (GameNetworkingSockets at public
// lobbies, BL-1881) rewrites that one file and nothing else.
//
// THE NETWORK INVARIANT (TECH_FOUNDATIONS.md § Agent interface, amended Ben
// 2026-12-11): this connects Io instances to each other and nothing else. It
// carries lockstep messages; it never reaches a model, a cloud service or an
// API, and holds no key. Whatever arrives is UNTRUSTED bytes: the transport
// delivers them verbatim, and the session layer validates every field.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace net
{

/// A connection's handle, unique for the transport's lifetime (never reused).
using conn_id = std::uint32_t;

struct transport_event
{
    enum class kind : std::uint8_t
    {
        none,
        connected,    ///< A peer finished connecting (host: a new client; client: the host).
        received,     ///< One whole message arrived from `conn`; bytes in `data`.
        disconnected, ///< The peer left or timed out.
    };
    kind                      what = kind::none;
    conn_id                   conn = 0;
    std::vector<std::uint8_t> data;
};

class transport
{
public:
    /// The largest message the transport will carry in either direction. A
    /// larger one is refused by the library before it reaches the session.
    static constexpr std::size_t max_message_bytes = 1u << 20; // 1 MiB

    /// Listen on @p bind_address:@p port (an empty address = every interface)
    /// for up to @p max_peers clients. Null, with @p err set, on failure.
    static std::unique_ptr<transport> listen(const std::string& bind_address, std::uint16_t port,
                                             std::size_t max_peers, std::string* err);

    /// Connect to @p host_name:@p port and block up to @p timeout_ms for the
    /// handshake. Null, with @p err set, on failure. The host is the one peer,
    /// conn id 1.
    static std::unique_ptr<transport> connect(const std::string& host_name, std::uint16_t port,
                                              std::uint32_t timeout_ms, std::string* err);

    virtual ~transport() = default;

    /// Queue @p bytes to @p conn, reliable and ordered. False when the
    /// connection is unknown or the library refused the packet.
    virtual bool send(conn_id conn, const std::vector<std::uint8_t>& bytes) = 0;

    /// Wait up to @p timeout_ms (0 = do not wait) for one event. False when
    /// none arrived; `ev.what` is then `none`.
    virtual bool poll(transport_event& ev, std::uint32_t timeout_ms) = 0;

    /// Push every queued packet onto the wire now.
    virtual void flush() = 0;

    /// Disconnect @p conn gracefully (queued packets are sent first).
    virtual void disconnect(conn_id conn) = 0;

protected:
    transport() = default;
    transport(const transport&) = delete;
    transport& operator=(const transport&) = delete;
};

} // namespace net
