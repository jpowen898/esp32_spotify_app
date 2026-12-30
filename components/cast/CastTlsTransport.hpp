/**
 * @file CastTlsTransport.hpp
 * @brief esp-tls link to a Cast receiver
 *
 * Cast receivers present self-signed device certificates, so this link is encrypted but the peer
 * is not authenticated. It relies on CONFIG_ESP_TLS_SKIP_SERVER_CERT_VERIFY being enabled.
 */

#ifndef __CASTTLSTRANSPORT_HPP__
#define __CASTTLSTRANSPORT_HPP__

#include "CastClient.hpp"
#include "esp_tls.h"

class CastTlsTransport : public CastTransport
{
public:
    ~CastTlsTransport() override
    {
        close();
    }

    bool open(const std::string& host, int port, int timeout_ms) override;
    void close() override;
    bool isOpen() const override
    {
        return m_tls != nullptr;
    }
    int  read(uint8_t* buf, size_t len, int timeout_ms) override;
    bool write(const uint8_t* buf, size_t len) override;

private:
    esp_tls_t* m_tls = nullptr;
    int        m_fd  = -1;
};

#endif // __CASTTLSTRANSPORT_HPP__
