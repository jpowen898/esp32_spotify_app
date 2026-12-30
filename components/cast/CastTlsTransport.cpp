/**
 * @file CastTlsTransport.cpp
 * @brief esp-tls link to a Cast receiver
 */

#include "CastTlsTransport.hpp"
#include <sys/select.h>
#include "lwip/sockets.h"

bool CastTlsTransport::open(const std::string& host, int port, int timeout_ms)
{
    close();

    esp_tls_cfg_t cfg    = {};
    cfg.timeout_ms       = timeout_ms; // also bounds every later blocking read and write
    cfg.skip_common_name = true;

    m_tls = esp_tls_init();
    if (m_tls == nullptr)
        return false;
    if (esp_tls_conn_new_sync(host.c_str(), host.length(), port, &cfg, m_tls) != 1 ||
        esp_tls_get_conn_sockfd(m_tls, &m_fd) != ESP_OK)
    {
        close();
        return false;
    }

    // Requests are single small writes; never hold one back waiting for an ACK.
    int no_delay = 1;
    setsockopt(m_fd, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof(no_delay));
    return true;
}

void CastTlsTransport::close()
{
    if (m_tls != nullptr)
    {
        esp_tls_conn_destroy(m_tls);
        m_tls = nullptr;
    }
    m_fd = -1;
}

int CastTlsTransport::read(uint8_t* buf, size_t len, int timeout_ms)
{
    if (m_tls == nullptr)
        return -1;

    // Only wait on the socket when TLS has no decrypted bytes left over from the last record.
    if (esp_tls_get_bytes_avail(m_tls) <= 0)
    {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(m_fd, &read_fds);
        struct timeval tv;
        tv.tv_sec       = timeout_ms / 1000;
        tv.tv_usec      = (timeout_ms % 1000) * 1000;
        const int ready = select(m_fd + 1, &read_fds, nullptr, nullptr, &tv);
        if (ready == 0)
            return 0;
        if (ready < 0)
            return -1;
    }

    const ssize_t got = esp_tls_conn_read(m_tls, buf, len);
    if (got > 0)
        return static_cast<int>(got);
    if (got == ESP_TLS_ERR_SSL_WANT_READ || got == ESP_TLS_ERR_SSL_WANT_WRITE)
        return 0;
    return -1;
}

bool CastTlsTransport::write(const uint8_t* buf, size_t len)
{
    if (m_tls == nullptr)
        return false;

    size_t sent = 0;
    while (sent < len)
    {
        const ssize_t ret = esp_tls_conn_write(m_tls, buf + sent, len - sent);
        if (ret <= 0)
            return false;
        sent += ret;
    }
    return true;
}
