#include "net_transport.hpp"

// THE ONLY FILE THAT INCLUDES ENET (BL-1877; NR-1378). Everything ENet-shaped -
// hosts, peers, packets, its init refcount - stays behind this line, so a
// transport swap rewrites this file and the session layer never notices.
#include <enet/enet.h>

#include <cstring>
#include <map>
#include <mutex>

namespace net
{
namespace
{

// enet_initialize / enet_deinitialize are process-global; a refcount lets two
// transports (the loopback harness can hold a host and a client) share them.
std::mutex g_init_mx;
int        g_init_refs = 0;

bool enet_acquire()
{
    std::lock_guard lk(g_init_mx);
    if (g_init_refs == 0 && enet_initialize() != 0)
        return false;
    ++g_init_refs;
    return true;
}

void enet_release()
{
    std::lock_guard lk(g_init_mx);
    if (g_init_refs > 0 && --g_init_refs == 0)
        enet_deinitialize();
}

// One channel: everything the session sends is reliable and ordered.
constexpr std::size_t k_channels = 1;

// A peer is dropped only after this long without an acknowledgement. Generous on
// purpose: a headless instance services the socket between economy ticks, and a
// Debug tick can take many seconds. The session layer, not the transport, is
// what decides a dropped seat (MULTIPLAYER_PRINCIPLES.md § A dropped seat).
constexpr enet_uint32 k_timeout_min_ms = 120000;
constexpr enet_uint32 k_timeout_max_ms = 600000;

class enet_transport final : public transport
{
public:
    enet_transport(ENetHost* h) : m_host(h) {}

    ~enet_transport() override
    {
        if (m_host)
        {
            for (auto& [id, peer] : m_peers)
                enet_peer_disconnect_now(peer, 0);
            enet_host_flush(m_host);
            enet_host_destroy(m_host);
        }
        enet_release();
    }

    conn_id adopt(ENetPeer* peer)
    {
        const conn_id id = m_next++;
        peer->data = reinterpret_cast<void*>(static_cast<std::uintptr_t>(id));
        enet_peer_timeout(peer, 0, k_timeout_min_ms, k_timeout_max_ms);
        m_peers[id] = peer;
        return id;
    }

    bool send(conn_id conn, const std::vector<std::uint8_t>& bytes) override
    {
        const auto it = m_peers.find(conn);
        if (it == m_peers.end() || bytes.size() > max_message_bytes)
            return false;
        ENetPacket* p = enet_packet_create(bytes.empty() ? nullptr : bytes.data(), bytes.size(),
                                           ENET_PACKET_FLAG_RELIABLE);
        if (!p)
            return false;
        if (enet_peer_send(it->second, 0, p) != 0)
        {
            enet_packet_destroy(p);
            return false;
        }
        return true;
    }

    bool poll(transport_event& ev, std::uint32_t timeout_ms) override
    {
        ev = transport_event{};
        ENetEvent e;
        const int r = enet_host_service(m_host, &e, timeout_ms);
        if (r <= 0)
            return false;
        switch (e.type)
        {
            case ENET_EVENT_TYPE_CONNECT:
                ev.what = transport_event::kind::connected;
                ev.conn = adopt(e.peer);
                return true;
            case ENET_EVENT_TYPE_RECEIVE:
            {
                const conn_id id =
                    static_cast<conn_id>(reinterpret_cast<std::uintptr_t>(e.peer->data));
                ev.what = transport_event::kind::received;
                ev.conn = id;
                if (e.packet->dataLength <= max_message_bytes)
                    ev.data.assign(e.packet->data, e.packet->data + e.packet->dataLength);
                else
                    ev.data.clear(); // over the cap: delivered empty, so the session refuses it
                enet_packet_destroy(e.packet);
                return true;
            }
            case ENET_EVENT_TYPE_DISCONNECT:
            {
                const conn_id id =
                    static_cast<conn_id>(reinterpret_cast<std::uintptr_t>(e.peer->data));
                ev.what = transport_event::kind::disconnected;
                ev.conn = id;
                m_peers.erase(id);
                e.peer->data = nullptr;
                return true;
            }
            default:
                return false;
        }
    }

    void flush() override { enet_host_flush(m_host); }

    void disconnect(conn_id conn) override
    {
        const auto it = m_peers.find(conn);
        if (it == m_peers.end())
            return;
        enet_peer_disconnect_later(it->second, 0);
        enet_host_flush(m_host);
    }

private:
    ENetHost*                    m_host = nullptr;
    std::map<conn_id, ENetPeer*> m_peers;
    conn_id                      m_next = 1;
};

} // namespace

std::unique_ptr<transport> transport::listen(const std::string& bind_address, std::uint16_t port,
                                             std::size_t max_peers, std::string* err)
{
    if (!enet_acquire())
    {
        if (err) *err = "enet_initialize failed";
        return nullptr;
    }
    ENetAddress addr;
    std::memset(&addr, 0, sizeof addr);
    addr.host = ENET_HOST_ANY;
    if (!bind_address.empty() && enet_address_set_host_ip(&addr, bind_address.c_str()) != 0)
    {
        enet_release();
        if (err) *err = "cannot bind to '" + bind_address + "'";
        return nullptr;
    }
    addr.port = port;
    ENetHost* h = enet_host_create(&addr, max_peers, k_channels, 0, 0);
    if (!h)
    {
        enet_release();
        if (err) *err = "enet_host_create failed (port in use?)";
        return nullptr;
    }
    h->maximumPacketSize = max_message_bytes;
    return std::make_unique<enet_transport>(h);
}

std::unique_ptr<transport> transport::connect(const std::string& host_name, std::uint16_t port,
                                              std::uint32_t timeout_ms, std::string* err)
{
    if (!enet_acquire())
    {
        if (err) *err = "enet_initialize failed";
        return nullptr;
    }
    ENetHost* h = enet_host_create(nullptr, 1, k_channels, 0, 0);
    if (!h)
    {
        enet_release();
        if (err) *err = "enet_host_create (client) failed";
        return nullptr;
    }
    h->maximumPacketSize = max_message_bytes;
    auto t = std::make_unique<enet_transport>(h);

    ENetAddress addr;
    std::memset(&addr, 0, sizeof addr);
    if (enet_address_set_host(&addr, host_name.c_str()) != 0)
    {
        if (err) *err = "cannot resolve host '" + host_name + "'";
        return nullptr;
    }
    addr.port = port;
    ENetPeer* peer = enet_host_connect(h, &addr, k_channels, 0);
    if (!peer)
    {
        if (err) *err = "enet_host_connect failed";
        return nullptr;
    }
    ENetEvent e;
    if (enet_host_service(h, &e, timeout_ms) > 0 && e.type == ENET_EVENT_TYPE_CONNECT)
    {
        t->adopt(e.peer);
        return t;
    }
    enet_peer_reset(peer);
    if (err) *err = "no answer from the host within the timeout";
    return nullptr;
}

} // namespace net
