#include <cassert>
#include "../examples/waveshare_esp32_p4_eth/main/tcp_transport.h"

int main() {
    TcpTransport transport;
    uint8_t bytes[8]{};
    assert(!transport.connect(nullptr, 1025));
    assert(!transport.connect("invalid", 1025));
    assert(!transport.connect("192.0.2.1", 0));
    assert(transport.connect("192.0.2.1", 1025));
    assert(transport.writeAll(bytes, sizeof(bytes))); // Partial writes must be completed.
    assert(transport.read(bytes, sizeof(bytes)) == 0); // EAGAIN preserves the connection.
    assert(transport.connected());
    test_receive_count = 8;
    assert(transport.available() == 8);
    assert(transport.readExact(bytes, sizeof(bytes), 100));
    assert(bytes[7] == 0x42);
    assert(!transport.readExact(bytes, sizeof(bytes), 1)); // Timeout closes stale stream.
    assert(!transport.connected());
    assert(transport.connect("192.0.2.1", 1025));
    test_eof = true;
    assert(transport.available() == 0);
    assert(!transport.connected()); // Peek detects EOF without pending bytes.
    test_eof = false;
    test_connect_error = EINPROGRESS;
    assert(transport.connect("192.0.2.1", 1025));
    test_socket_error = ECONNREFUSED;
    assert(!transport.connect("192.0.2.1", 1025));
    assert(!transport.connected());
    test_socket_error = 0;
    test_writable = false;
    assert(!transport.connect("192.0.2.1", 1025));
    test_writable = true;
    assert(transport.connect("192.0.2.1", 1025));
    test_send_limit = 0;
    assert(!transport.writeAll(bytes, sizeof(bytes)));
    assert(!transport.connected());
    assert(test_close_count >= 6);
}
