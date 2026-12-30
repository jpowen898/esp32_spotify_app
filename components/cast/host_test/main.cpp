/**
 * @file main.cpp
 * @brief Host test that drives CastClient against a real Cast device over OpenSSL
 *
 * Built and run by tools/cast_host_test.sh. It exercises the same protocol code the knob runs,
 * so Cast changes can be checked from a laptop on the same LAN before flashing.
 */

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netdb.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include "CastClient.hpp"

namespace
{
/// OpenSSL link limited to TLS 1.2, like the knob's mbedTLS build.
class OpenSslTransport : public CastTransport
{
public:
    ~OpenSslTransport() override
    {
        close();
    }

    bool open(const std::string& host, int port, int timeout_ms) override
    {
        close();
        addrinfo hints    = {};
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* address = nullptr;
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &address) != 0)
            return false;

        m_fd       = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
        setsockopt(m_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(m_fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)); // also bounds connect()
        const bool connected = ::connect(m_fd, address->ai_addr, address->ai_addrlen) == 0;
        freeaddrinfo(address);
        if (!connected)
        {
            close();
            return false;
        }

        m_ctx = SSL_CTX_new(TLS_client_method());
        SSL_CTX_set_max_proto_version(m_ctx, TLS1_2_VERSION);
        SSL_CTX_set_verify(m_ctx, SSL_VERIFY_NONE, nullptr);
        m_ssl = SSL_new(m_ctx);
        SSL_set_fd(m_ssl, m_fd);
        if (SSL_connect(m_ssl) != 1)
        {
            close();
            return false;
        }
        return true;
    }

    void close() override
    {
        if (m_ssl != nullptr)
            SSL_free(m_ssl);
        if (m_ctx != nullptr)
            SSL_CTX_free(m_ctx);
        if (m_fd >= 0)
            ::close(m_fd);
        m_ssl = nullptr;
        m_ctx = nullptr;
        m_fd  = -1;
    }

    bool isOpen() const override
    {
        return m_ssl != nullptr;
    }

    int read(uint8_t* buf, size_t len, int timeout_ms) override
    {
        if (m_ssl == nullptr)
            return -1;
        if (SSL_pending(m_ssl) <= 0)
        {
            pollfd    pfd   = {m_fd, POLLIN, 0};
            const int ready = ::poll(&pfd, 1, timeout_ms);
            if (ready == 0)
                return 0;
            if (ready < 0)
                return -1;
        }
        const int got = SSL_read(m_ssl, buf, static_cast<int>(len));
        if (got > 0)
            return got;
        const int error = SSL_get_error(m_ssl, got);
        return (error == SSL_ERROR_WANT_READ || error == SSL_ERROR_WANT_WRITE) ? 0 : -1;
    }

    bool write(const uint8_t* buf, size_t len) override
    {
        return m_ssl != nullptr && SSL_write(m_ssl, buf, static_cast<int>(len)) == (int) len;
    }

private:
    SSL_CTX* m_ctx = nullptr;
    SSL*     m_ssl = nullptr;
    int      m_fd  = -1;
};

double nowMs()
{
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

void printStatus(const char* label, const CastClient::ReceiverStatus& status)
{
    printf("%s: level %.4f%s, step %.4f, standby %d, app '%s' (%s / %s) %s\n", label, status.level,
           status.muted ? " (muted)" : "", status.step_interval, status.standby,
           status.app_name.c_str(), status.app_id.c_str(), status.universal_app_id.c_str(),
           status.app_type.c_str());
}

int usage()
{
    fprintf(stderr, "usage: cast_host_test <host> <command>\n"
                    "  status            print the receiver status\n"
                    "  hold <seconds>    keep the link serviced and report whether it survives\n"
                    "  volume <level>    set the volume (0.0-1.0) the way the knob does\n"
                    "  launch <appId>    launch an app and print the resulting status\n");
    return 2;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 3)
        return usage();
    const std::string host    = argv[1];
    const std::string command = argv[2];
    const char*       arg     = argc > 3 ? argv[3] : nullptr;

    OpenSslTransport           transport;
    CastClient                 cast(transport);
    CastClient::ReceiverStatus status;

    double start = nowMs();
    if (!cast.connect(host, 4000))
    {
        fprintf(stderr, "connect failed\n");
        return 1;
    }
    printf("connected in %.0f ms\n", nowMs() - start);

    start = nowMs();
    if (!cast.getStatus(status))
    {
        fprintf(stderr, "GET_STATUS failed\n");
        return 1;
    }
    printf("GET_STATUS answered in %.1f ms\n", nowMs() - start);
    printStatus("status", status);

    if (command == "status")
    {
        return 0;
    }
    if (command == "hold" && arg != nullptr)
    {
        // Mirrors the idle half of the CastVolume worker loop.
        const double end         = nowMs() + atof(arg) * 1000;
        double       lastRefresh = nowMs();
        float        lastLevel   = status.level;
        while (nowMs() < end)
        {
            if (!cast.poll(250))
            {
                fprintf(stderr, "link dropped after %.1f s\n", (nowMs() - start) / 1000);
                return 1;
            }
            if (cast.status().level != lastLevel)
            {
                lastLevel = cast.status().level;
                printf("[%5.1f s] level changed to %.4f\n", (nowMs() - start) / 1000, lastLevel);
            }
            if (nowMs() - lastRefresh >= 5000)
            {
                lastRefresh = nowMs();
                cast.sendStatusRequest();
            }
        }
        printf("link still up after %s s\n", arg);
        return 0;
    }
    if (command == "volume" && arg != nullptr)
    {
        start = nowMs();
        if (!cast.sendVolume(static_cast<float>(atof(arg))))
        {
            fprintf(stderr, "SET_VOLUME send failed\n");
            return 1;
        }
        printf("SET_VOLUME written in %.2f ms\n", nowMs() - start);
        if (!cast.poll(1000))
        {
            fprintf(stderr, "link dropped\n");
            return 1;
        }
        printStatus("after", cast.status());
        return 0;
    }
    if (command == "launch" && arg != nullptr)
    {
        start         = nowMs();
        const bool ok = cast.launch(arg, status);
        printf("LAUNCH %s in %.0f ms\n", ok ? "confirmed" : "failed", nowMs() - start);
        if (ok)
            printStatus("after", status);
        return ok ? 0 : 1;
    }
    return usage();
}
