// Pure host-side policy checks. No sockets, DNS lookups or guest are involved.
#include "egress.hpp"

#include <cassert>
#include <cstdio>
#include <limits>

#ifdef NDEBUG
#error The egress policy tests require assertions.
#endif

namespace {
using namespace orbit;
using std::string;
using std::string_view;

void address(string_view url, string_view host = {}) {
    assert(publicHost(url) == host);
    assert(publicAddress(url) == !host.empty());
}

void name(const string& host, bool accepted) {
    assert(publicName(host) == accepted);
    const string expected = accepted ? host : "";
    address("https://" + host + "/", expected);
    assert(connectHost("CONNECT " + host + ":443 HTTP/1.1\r\n\r\n") == expected);
}

void namesAndUrls() {
    for (auto host : {"example.org", "www.kernel.org", "a.co", "7.web-2.Example.ORG",
                      "xn--bcher-kva.de", "api.localhost.org", "notlocal.org"})
        name(host, true);
    for (auto host : {"", "localhost", "server", "example.", "example.o", ".example.org",
                      "a..org", "-a.org", "a-.org", "a.-org", "a.org-", "foo_bar.org",
                      "bad name.org", "host.org\t", "user@host.org", "host%2eorg",
                      "127.0.0.1", "127.1", "2130706433", "0177.00.0.1", "0x7f.0x01",
                      "example.0Xab", "example.123", "[::1]", "::1", "127.0.0.1.nEt.local",
                      "host.LOCALHOST", "name.Internal", "my.home.arpa", "dns.arpa",
                      "a.lan", "a.onion", "a.invalid", "a.test", "a.example"})
        name(host, false);
    name(string("bad") + '\0' + ".org", false);
    name(string("b") + char(0x80) + ".org", false);
    const string label(63, 'a');
    name(label + ".org", true);
    name(label + "a.org", false);
    const string limit = label + "." + label + "." + label + "." + string(61, 'b');
    assert(limit.size() == 253);
    name(limit, true);
    name(limit + "b", false);

    assert(runtimeStatus("forbidden") && runtimeStatus("") && !runtimeStatus("https://example.org/"));
    assert(!runtimeStatus("tls\\nextra") && !runtimeStatus("network detail"));
    assert(!publicAddressIssue("https://www.bilibili.com/video/BV1GJ411x7h7/?p=2"));
    assert(string_view(publicAddressIssue("http://example.org")) == "scheme");
    assert(string_view(publicAddressIssue("https://example.org:80/")) == "port");
    assert(string_view(publicAddressIssue("https://127.0.0.1/")) == "host");
    assert(string_view(publicAddressIssue("https://x@example.org")) == "invalid_url");
    address("https://example.org", "example.org");
    address("https://example.org:443", "example.org");
    address("https://Example.ORG:443/a%20b?q=a#top", "Example.ORG");
    address("https://example.org?name=other.org", "example.org");
    address("https://example.org#anchor", "example.org");
    for (auto url : {"", "example.org", "https://", "https:///host.org", "http://example.org/",
                     "file:///page", "https://user:pass@example.org/", "https://example.org:80",
                     "https://example.org:8443/", "https://example.org:0443", "https://example.org:",
                     "https://example.org:443:443", "https://example.org/path with space",
                     "https://example.org/\r\n", "https://example.org/\\", "https://example.org/\""})
        address(url);
    const string prefix = "https://example.org/";
    for (char c : {'\0', '\t', char(0x7f), char(0xff)}) address(prefix + c + "suffix");
    const string full = prefix + string(2048 - prefix.size(), 'a');
    address(full, "example.org");
    address(full + "b");
    assert(allowedAddress(origin) && !publicAddress(origin));
}

void requests() {
    const string line = "CONNECT example.org:443 HTTP/1.1";
    const string request = line + "\r\nHost: example.org:443\r\n\r\n";
    assert(connectHost(request) == "example.org");
    assert(connectHost("CONNECT www.kernel.org:443 HTTP/1.0\r\n\r\n") == "www.kernel.org");
    for (auto invalid : {"", "GET / HTTP/1.1", "connect example.org:443 HTTP/1.1",
                         " CONNECT example.org:443 HTTP/1.1", "CONNECT  example.org:443 HTTP/1.1",
                         "CONNECT\texample.org:443 HTTP/1.1", "CONNECT :443 HTTP/1.1",
                         "CONNECT example.org HTTP/1.1", "CONNECT example.org:80 HTTP/1.1",
                         "CONNECT example.org:0443 HTTP/1.1", "CONNECT example.org:443/ HTTP/1.1",
                         "CONNECT https://example.org:443 HTTP/1.1", "CONNECT example.org:443",
                         "CONNECT example.org:443  HTTP/1.1", "CONNECT example.org:443 HTTP/2",
                         "CONNECT example.org:443 HTTP/1.1 "})
        assert(connectHost(string(invalid) + "\r\n\r\n").empty());
    assert(connectHost(line + "\n\n").empty());
    assert(connectHost(line + "\r\n").empty());
    assert(connectHost(line + "\r\nX-Test: " + '\0' + "\r\n\r\n").empty());
    assert(connectHost(request + "trailing").empty());
    assert(connectHost(request + request).empty());
    const string head = line + "\r\nX-Test: ";
    const string full = head + string(8192 - head.size() - 4, 'x') + "\r\n\r\n";
    assert(connectHost(full) == "example.org");
    assert(connectHost(full.substr(0, full.size()-4) + "x\r\n\r\n").empty());
}

constexpr uint32_t ip(uint32_t a, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0) {
    return (a << 24) | (b << 16) | (c << 8) | d;
}

void ranges() {
    // Check both rejected endpoints, an interior address and the immediately
    // adjacent accepted addresses. All intervals here are disjoint.
    struct Range { uint32_t first, last; };
    constexpr Range blocked[] = {
        {ip(0), ip(0,255,255,255)}, {ip(10), ip(10,255,255,255)},
        {ip(100,64), ip(100,127,255,255)}, {ip(127), ip(127,255,255,255)},
        {ip(169,254), ip(169,254,255,255)}, {ip(172,16), ip(172,31,255,255)},
        {ip(192,0,0), ip(192,0,0,255)}, {ip(192,0,2), ip(192,0,2,255)},
        {ip(192,88,99), ip(192,88,99,255)}, {ip(192,168), ip(192,168,255,255)},
        {ip(198,18), ip(198,19,255,255)}, {ip(198,51,100), ip(198,51,100,255)},
        {ip(203,0,113), ip(203,0,113,255)}, {ip(224), ip(255,255,255,255)}
    };
    for (auto r : blocked) {
        assert(!internetIPv4(r.first));
        assert(!internetIPv4(r.first + (r.last-r.first)/2));
        assert(!internetIPv4(r.last));
        if (r.first) assert(internetIPv4(r.first-1));
        if (r.last != std::numeric_limits<uint32_t>::max()) assert(internetIPv4(r.last+1));
    }
    assert(internetIPv4(ip(1,1,1,1)) && internetIPv4(ip(8,8,8,8)));
    assert(!internetIPv4(ip(127,0,0,1)) && !internetIPv4(ip(169,254,169,254)));
    assert(!internetIPv4(ip(239,255,255,255)) && !internetIPv4(ip(240)));
}
} // namespace

int main() {
    namesAndUrls();
    requests();
    ranges();
    std::puts("Orbit Web: hostname, HTTPS URL, CONNECT framing and IPv4 range checks passed");
}
