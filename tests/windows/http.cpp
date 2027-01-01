// Checks that HTTP requests end promptly when they are cancelled or run out of
// time, using loopback servers that answer slowly or never.
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>

#include <gpui/desktop.h>
#include <gpui/http.h>

#include <functional>
#include <future>
#include <iostream>
#include <thread>
using namespace gpui;
namespace {
using Clock = std::chrono::steady_clock;
// Generous for a busy machine and far below the limits these requests use.
constexpr Tick prompt{2000};
void expect(bool ok, const std::string& message) {
  if (!ok)
    throw std::runtime_error(message);
}
struct Winsock {
  Winsock() {
    WSADATA data{};
    expect(WSAStartup(MAKEWORD(2, 2), &data) == 0, "Winsock");
  }
  Winsock(const Winsock&) = delete;
  Winsock& operator=(const Winsock&) = delete;
  Winsock(Winsock&&) = delete;
  Winsock& operator=(Winsock&&) = delete;
  ~Winsock() { WSACleanup(); }
};
struct Socket {
  SOCKET s;
  explicit Socket(SOCKET handle) : s(handle) { expect(s != INVALID_SOCKET, "socket"); }
  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;
  Socket(Socket&&) = delete;
  Socket& operator=(Socket&&) = delete;
  ~Socket() { closesocket(s); }
};
// Accepts connections without answering them.
struct Silent {
  Socket listener{socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)};
  uint16_t port = 0;
  Silent() {
    sockaddr_in host{};
    host.sin_family = AF_INET;
    host.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int length = sizeof host;
    expect(bind(listener.s, reinterpret_cast<sockaddr*>(&host), length) == 0 &&
               getsockname(listener.s, reinterpret_cast<sockaddr*>(&host), &length) == 0 &&
               listen(listener.s, SOMAXCONN) == 0,
           "loopback bind");
    port = ntohs(host.sin_port);
  }
  std::string secure_url() const { return "https://127.0.0.1:" + std::to_string(port) + "/x"; }
};
void write(SOCKET client, std::string_view text) {
  send(client, text.data(), int(text.size()), 0);
}
// Reads one request, then hands the connection to the test.
struct Answering : Silent {
  std::jthread worker;
  explicit Answering(std::function<void(SOCKET, std::stop_token)> answer)
      : worker([this, answer = std::move(answer)](std::stop_token stop) {
          const auto handle = accept(listener.s, nullptr, nullptr);
          if (handle == INVALID_SOCKET)
            return;
          Socket client(handle);
          std::array<char, 4096> request{};
          if (recv(client.s, request.data(), int(request.size()), 0) > 0)
            answer(client.s, stop);
        }) {}
};
template <class F>
Tick timed(F fn) {
  const auto start = Clock::now();
  fn();
  return std::chrono::duration_cast<Tick>(Clock::now() - start);
}
template <class F>
std::string failure(F fn) {
  try {
    fn();
  } catch (const std::runtime_error& e) {
    return e.what();
  }
  return {};
}
// Cancels while fn waits and returns how long fn needed to notice.
template <class F>
Tick cancel(F fn) {
  std::stop_source stop;
  Clock::time_point requested;
  std::jthread user([&] {
    std::this_thread::sleep_for(Tick(300));
    requested = Clock::now();
    stop.request_stop();
  });
  fn(stop.get_token());
  const auto returned = Clock::now();
  user.join();
  expect(returned >= requested, "request ended before it was cancelled");
  return std::chrono::duration_cast<Tick>(returned - requested);
}
void cancellation() {
  Silent server;
  auto waited = cancel([&](std::stop_token stop) {
    expect(fetch_local_image(server.port, stop).empty(), "cancelled image");
  });
  expect(waited < prompt, "cancel while waiting for a response took " + std::to_string(waited.count()) + " ms");
  waited = cancel([&](std::stop_token stop) {
    HttpRequest request{server.secure_url()};
    request.timeout(Tick(20000));
    const auto response = WindowsHttpClient().send(request, stop);
    expect(!response.status && response.bytes.empty(), "cancelled response");
  });
  expect(waited < prompt, "cancel while connecting took " + std::to_string(waited.count()) + " ms");
}
void cancelled_download() {
  Answering server([](SOCKET client, std::stop_token stop) {
    write(client, "HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\npartial");
    while (!stop.stop_requested())
      std::this_thread::sleep_for(Tick(10));
  });
  const auto waited = cancel([&](std::stop_token stop) {
    expect(fetch_local_image(server.port, stop).empty(), "cancelled download");
  });
  expect(waited < prompt, "cancel during a download took " + std::to_string(waited.count()) + " ms");
}
void time_limits() {
  Silent server;
  std::string error;
  HttpRequest request{server.secure_url()};
  request.timeout(Tick(500));
  expect(request.limit == Tick(500) && request.deadline == Tick(500), "timeout bounds the whole request");
  auto elapsed = timed([&] {
    error = failure([&] {
      WindowsHttpClient().send(request);
    });
  });
  expect(!error.empty() && elapsed >= Tick(400) && elapsed < prompt,
         "timeout took " + std::to_string(elapsed.count()) + " ms");
  request.limit = Tick(20000);
  elapsed = timed([&] {
    error = failure([&] {
      WindowsHttpClient().send(request);
    });
  });
  expect(error == "HTTP timeout" && elapsed < prompt, "deadline took " + std::to_string(elapsed.count()) + " ms");
  request.deadline = Tick(0);
  try {
    WindowsHttpClient().send(request);
    throw std::logic_error("accepted an empty deadline");
  } catch (const std::invalid_argument&) {}
}
void responses() {
  Answering missing([](SOCKET client, std::stop_token) {
    write(client, "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 4\r\n\r\ngone");
  });
  expect(failure([&] {
           fetch_local_image(missing.port);
         }) == "image response status 404 gone",
         "status preview");
  Answering slow([](SOCKET client, std::stop_token) {
    write(client, "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 10\r\n\r\n");
    for (int i = 0; i < 10; ++i) {
      std::this_thread::sleep_for(Tick(20));
      write(client, "x");
    }
  });
  expect(fetch_local_image(slow.port) == std::vector<unsigned char>(10, 'x'), "response in parts");
  Answering dropped([](SOCKET, std::stop_token) {});
  expect(!failure([&] {
            fetch_local_image(dropped.port);
          }).empty(),
         "closed connection");
}
// WinHTTP still holds the buffers when an abandoned request returns.
void abandoned() {
  Silent server;
  for (int i = 0; i < 40; ++i) {
    std::stop_source stop;
    std::jthread user([&] {
      std::this_thread::sleep_for(std::chrono::microseconds(250 * i));
      stop.request_stop();
    });
    expect(fetch_local_image(server.port, stop.get_token()).empty(), "abandoned request");
  }
}
// Each request must give back every handle it used.
void handle_growth() {
  Silent server;
  const std::jthread worker([&](std::stop_token stop) {
    while (!stop.stop_requested()) {
      fd_set ready;
      FD_ZERO(&ready);
      FD_SET(server.listener.s, &ready);
      const timeval wait{0, 10000};
      if (select(0, &ready, nullptr, nullptr, &wait) != 1)
        continue;
      Socket client(accept(server.listener.s, nullptr, nullptr));
      std::array<char, 4096> request{};
      if (recv(client.s, request.data(), int(request.size()), 0) > 0)
        write(client.s, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok");
    }
  });
  auto handles = [] {
    DWORD count = 0;
    expect(GetProcessHandleCount(GetCurrentProcess(), &count) != FALSE, "handle count");
    return int(count);
  };
  auto run = [&](int count) {
    for (int i = 0; i < count; ++i)
      expect(fetch_local_image(server.port).size() == 2, "response");
    return handles();
  };
  const auto before = run(20);
  const auto after = run(100);
  expect(after - before < 40, "100 requests kept " + std::to_string(after - before) + " handles");
}
}  // namespace
int main() try {
  Winsock winsock;
  for (auto [name, run] : {std::pair{"cancellation", cancellation},
                           {"cancelled download", cancelled_download},
                           {"time limits", time_limits},
                           {"responses", responses},
                           {"abandoned requests", abandoned},
                           {"handle growth", handle_growth}}) {
    std::cout << name << " took " << timed(run).count() << " ms\n";
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
