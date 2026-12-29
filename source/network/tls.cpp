// MuseNX2 — SPDX-License-Identifier: MIT
#include "network/tls.h"

#include <SDL2/SDL.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <mbedtls/base64.h>
#include <mbedtls/error.h>
#include <mbedtls/platform_time.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "platform/platform.h"

extern "C" mbedtls_ms_time_t mbedtls_ms_time() { return mbedtls_ms_time_t(SDL_GetTicks64()); }

namespace mnx::net {
namespace {
#ifdef MSG_NOSIGNAL
constexpr int kQuiet = MSG_NOSIGNAL;  // a closed socket is an error, not a signal
#else
constexpr int kQuiet = 0;
#endif
int randomForTls(void*, unsigned char* out, size_t size) {
    return platform::randomBytes(out, size) ? 0 : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

bool wait(int fd, short what, int ms) {
    pollfd p{fd, what, 0};
    return ::poll(&p, 1, ms) > 0;
}
}  // namespace

double monotonic() { return double(SDL_GetPerformanceCounter()) / double(SDL_GetPerformanceFrequency()); }

std::string base64(const uint8_t* data, size_t size) {
    std::string out((size + 2) / 3 * 4 + 1, '\0');
    size_t n = 0;
    mbedtls_base64_encode(reinterpret_cast<unsigned char*>(&out[0]), out.size(), &n, data, size);
    out.resize(n);
    return out;
}

void sha256(const void* data, size_t size, uint8_t out[32]) {
    mbedtls_sha256(static_cast<const unsigned char*>(data), size, out, 0);
}

bool Trust::load(const std::string& path, Trust& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char block[4096];
    size_t n;
    out.roots.clear();
    while ((n = std::fread(block, 1, sizeof block, f)) > 0) out.roots.append(block, n);
    std::fclose(f);
    return out.roots.find("BEGIN CERTIFICATE") != std::string::npos;
}

struct TlsStream::Impl {
    int fd = -1;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config config;
    mbedtls_x509_crt roots;
    Impl() {
        mbedtls_ssl_init(&ssl);
        mbedtls_ssl_config_init(&config);
        mbedtls_x509_crt_init(&roots);
    }
    ~Impl() {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&roots);
        if (fd >= 0) ::close(fd);
    }
    static int send(void* self, const unsigned char* data, size_t size) {
        ssize_t n = ::send(static_cast<Impl*>(self)->fd, data, size, kQuiet);
        if (n >= 0) return int(n);
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_CONN_EOF;
    }
    static int receive(void* self, unsigned char* data, size_t size) {
        ssize_t n = ::recv(static_cast<Impl*>(self)->fd, data, size, 0);
        if (n > 0) return int(n);
        if (n == 0) return MBEDTLS_ERR_SSL_CONN_EOF;
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_CONN_EOF;
    }
};

TlsStream::TlsStream() = default;
TlsStream::~TlsStream() { close(); }

void TlsStream::close() {
    if (impl_) mbedtls_ssl_close_notify(&impl_->ssl);
    impl_.reset();
}

bool TlsStream::open(const std::string& host, int port, const Trust& trust, double seconds, const std::atomic<bool>* cancel,
                     std::string& error) {
    close();
    info_ = {};
    auto fail = [&](const std::string& why) {
        error = why;
        impl_.reset();
        return false;
    };
    const double start = monotonic(), end = start + seconds;
    auto over = [&] { return monotonic() > end || (cancel && *cancel); };

    std::string address = host;
    auto route = trust.routes.find(host);
    if (route != trust.routes.end()) {
        address = route->second.first;
        port = route->second.second;
    }
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    const int e = ::getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &found);
    info_.dnsMs = (monotonic() - start) * 1000;
    if (e || !found) return fail("dns " + std::to_string(e));

    impl_ = std::make_unique<Impl>();
    const double dialled = monotonic();
    std::string why = "no address";
    for (addrinfo* a = found; a && !over(); a = a->ai_next) {
        const int fd = ::socket(a->ai_family, SOCK_STREAM, 0);
        if (fd < 0) {
            why = "socket " + std::to_string(errno);
            continue;
        }
        ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        int bad = ::connect(fd, a->ai_addr, a->ai_addrlen) == 0 ? 0 : errno;
        if (bad == EINPROGRESS) {
            while (!over() && !wait(fd, POLLOUT, 100)) {
            }
            socklen_t size = sizeof bad;
            if (over()) bad = ETIMEDOUT;
            else if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &bad, &size) < 0) bad = errno;
        }
        if (bad) {
            why = "connect " + std::to_string(bad);
            ::close(fd);
            continue;
        }
        char text[INET_ADDRSTRLEN] = "";
        ::inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(a->ai_addr)->sin_addr, text, sizeof text);
        info_.address = text;
        int on = 1;
        ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        impl_->fd = fd;
        break;
    }
    ::freeaddrinfo(found);
    if (impl_->fd < 0) return fail(why);
    info_.connectMs = (monotonic() - dialled) * 1000;

    const double shaking = monotonic();
    Impl& t = *impl_;
    if (mbedtls_x509_crt_parse(&t.roots, reinterpret_cast<const unsigned char*>(trust.roots.c_str()), trust.roots.size() + 1) < 0 ||
        !t.roots.version)
        return fail("no trusted roots");
    if (mbedtls_ssl_config_defaults(&t.config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT))
        return fail("tls setup");
    mbedtls_ssl_conf_authmode(&t.config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t.config, &t.roots, nullptr);
    mbedtls_ssl_conf_rng(&t.config, randomForTls, nullptr);
    mbedtls_ssl_conf_min_tls_version(&t.config, MBEDTLS_SSL_VERSION_TLS1_2);
    if (mbedtls_ssl_setup(&t.ssl, &t.config) || mbedtls_ssl_set_hostname(&t.ssl, host.c_str())) return fail("tls setup");
    mbedtls_ssl_set_bio(&t.ssl, &t, Impl::send, Impl::receive, nullptr);
    int r;
    while ((r = mbedtls_ssl_handshake(&t.ssl)) != 0) {
        if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
            char text[160];
            if (r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
                mbedtls_x509_crt_verify_info(text, sizeof text, "", mbedtls_ssl_get_verify_result(&t.ssl));
                for (char* p = text; *p; p++)
                    if (*p == '\n') *p = ' ';
                return fail(std::string("certificate refused: ") + text);
            }
            std::snprintf(text, sizeof text, "tls handshake -0x%04x", unsigned(-r));
            return fail(text);
        }
        if (over()) return fail(cancel && *cancel ? "cancelled" : "tls handshake: no answer in time");
        wait(t.fd, r == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, 100);
    }
    info_.handshakeMs = (monotonic() - shaking) * 1000;
    info_.version = mbedtls_ssl_get_version(&t.ssl);
    info_.cipher = mbedtls_ssl_get_ciphersuite(&t.ssl);
    return true;
}

int TlsStream::read(uint8_t* out, size_t size, int ms) {
    if (!impl_) return -1;
    const double end = monotonic() + ms / 1000.0;
    for (;;) {
        const int n = mbedtls_ssl_read(&impl_->ssl, out, size);
        if (n > 0) return n;
        if (n != MBEDTLS_ERR_SSL_WANT_READ && n != MBEDTLS_ERR_SSL_WANT_WRITE) return -1;
        const int left = int((end - monotonic()) * 1000);
        if (left <= 0) return 0;
        wait(impl_->fd, n == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, left);
    }
}

bool TlsStream::write(const uint8_t* data, size_t size, int ms) {
    if (!impl_) return false;
    const double end = monotonic() + ms / 1000.0;
    while (size) {
        const int n = mbedtls_ssl_write(&impl_->ssl, data, size);
        if (n > 0) {
            data += n;
            size -= size_t(n);
            continue;
        }
        if ((n != MBEDTLS_ERR_SSL_WANT_READ && n != MBEDTLS_ERR_SSL_WANT_WRITE) || monotonic() > end) return false;
        wait(impl_->fd, n == MBEDTLS_ERR_SSL_WANT_READ ? POLLIN : POLLOUT, 100);
    }
    return true;
}
}  // namespace mnx::net
