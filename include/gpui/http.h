#pragma once
#include <gpui/image_request.h>

#include <cstdlib>
#include <istream>

namespace gpui {
class AsyncBody {
  std::vector<unsigned char> bytes;

 public:
  static AsyncBody empty() { return {}; }
  static AsyncBody from_bytes(std::vector<unsigned char> value) {
    ImageRequest::check_size(value.size());
    AsyncBody body;
    body.bytes = std::move(value);
    return body;
  }
  static AsyncBody from_reader(std::istream& input) {
    std::vector<unsigned char> bytes;
    std::array<char, 4096> chunk{};
    while (input.read(chunk.data(), chunk.size()) || input.gcount()) {
      auto n = input.gcount();
      ImageRequest::check_size(bytes.size() + static_cast<size_t>(n));
      bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + n);
    }
    if (input.bad() || !input.eof())
      throw std::runtime_error("body read error");
    return from_bytes(std::move(bytes));
  }
  std::span<const unsigned char> view() const& { return bytes; }
};
class CustomHeaders {
  std::map<std::string, std::string, std::less<>> entries;

 public:
  void set(std::string key, std::string value) {
    if (key.empty())
      throw std::invalid_argument("empty header");
    for (char& c : key) {
      if (c >= 'A' && c <= 'Z')
        c = char(c - 'A' + 'a');
      if (!(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-')
        throw std::invalid_argument("invalid header name");
    }
    if (key == "host" || key == "content-length" || key == "transfer-encoding" || key == "connection")
      throw std::invalid_argument("transport controlled header");
    for (auto c : value)
      if (static_cast<unsigned char>(c) < 32 || c == 127)
        throw std::invalid_argument("invalid header value");
    entries.insert_or_assign(std::move(key), std::move(value));
  }
  const auto& iter() const { return entries; }
  bool is_empty() const { return entries.empty(); }
};
struct HttpRequest {
  std::string url;
  bool post = false;
  AsyncBody body{};
  CustomHeaders headers{};
  // Longest wait without progress.
  Tick limit{ImageRequest::timeoutMs};
  bool redirect = false;
  // Longest time for the whole request.
  Tick deadline{ImageRequest::deadlineMs};
  // Bounds the whole request, including each wait.
  HttpRequest& timeout(Tick duration) {
    if (duration.count() <= 0 || duration.count() > INT32_MAX)
      throw std::invalid_argument("HTTP timeout");
    limit = deadline = duration;
    return *this;
  }
  HttpRequest& follow_redirects(bool value = true) {
    redirect = value;
    return *this;
  }
  HttpRequest& extra_headers(const CustomHeaders& extra) {
    for (auto& [key, value] : extra.iter())
      headers.set(key, value);
    return *this;
  }
  template <class F>
  HttpRequest& when(bool condition, F fn) {
    if (condition)
      fn(*this);
    return *this;
  }
  template <class T, class F>
  HttpRequest& when_some(const std::optional<T>& obj, F fn) {
    if (obj)
      fn(*this, *obj);
    return *this;
  }
};
struct HttpResponse {
  unsigned status;
  std::vector<unsigned char> bytes;
};
class FakeHttpClient;
class HttpClient {
 public:
  virtual ~HttpClient() = default;
  virtual HttpResponse send(const HttpRequest&, std::stop_token = {}) const = 0;
  virtual std::string user_agent() const { return "GPUI/1"; }
  virtual std::optional<std::string> proxy() const { return {}; }
  virtual FakeHttpClient* as_fake() { return nullptr; }
  HttpResponse get(std::string url, std::stop_token stop = {}) const { return send(HttpRequest{std::move(url)}, stop); }
  HttpResponse post_json(std::string url, std::string_view json, std::stop_token stop = {}) const {
    HttpRequest request{std::move(url), true};
    request.headers.set("content-type", "application/json");
    request.body = AsyncBody::from_bytes({json.begin(), json.end()});
    return send(request, stop);
  }
};
class BlockedHttpClient final : public HttpClient {
 public:
  HttpResponse send(const HttpRequest&, std::stop_token = {}) const override {
    throw std::runtime_error("HTTP disabled");
  }
};
class FakeHttpClient final : public HttpClient {
 public:
  using Handler = std::function<HttpResponse(const HttpRequest&)>;

 private:
  mutable std::mutex mutex;
  Handler handler;

 public:
  explicit FakeHttpClient(Handler fn) { replace_handler(std::move(fn)); }
  static auto create(Handler fn) { return std::make_shared<FakeHttpClient>(std::move(fn)); }
  static auto with_200_response(std::vector<unsigned char> bytes) {
    return create([body = std::move(bytes)](const auto&) {
      return HttpResponse{200, body};
    });
  }
  static auto with_404_response() {
    return create([](const auto&) {
      return HttpResponse{404, {}};
    });
  }
  void replace_handler(Handler fn) {
    if (!fn)
      throw std::invalid_argument("missing HTTP handler");
    std::lock_guard guard(mutex);
    handler = std::move(fn);
  }
  HttpResponse send(const HttpRequest& request, std::stop_token stop = {}) const override {
    if (stop.stop_requested())
      return {0, {}};
    Handler copy;
    {
      std::lock_guard guard(mutex);
      copy = handler;
    }
    return copy(request);
  }
  FakeHttpClient* as_fake() override { return this; }
};
#ifdef GPUI_HAS_WINDOWS
std::optional<std::string> read_proxy_from_env();
#endif
// Like GPUI, expose proxy metadata without replacing the injected transport.
class HttpClientWithProxy final : public HttpClient {
  std::shared_ptr<HttpClient> client;
  std::optional<std::string> server;
  static bool valid(std::string_view value) {
    auto pos = value.find("://");
    return pos != value.npos && pos > 0 && pos + 3 < value.size() && value.find_first_of(" \r\n\t") == value.npos;
  }
  HttpClientWithProxy(std::shared_ptr<HttpClient> source, std::optional<std::string> url, bool environment)
      : client(std::move(source)), server(std::move(url)) {
    if (!client)
      throw std::invalid_argument("empty HTTP client");
    if (server && !valid(*server)) {
      if (!environment)
        throw std::invalid_argument("invalid proxy URL");
      server.reset();
    }
#ifdef GPUI_HAS_WINDOWS
    if (!server && environment)
      server = read_proxy_from_env();
#endif
  }

 public:
  explicit HttpClientWithProxy(std::shared_ptr<HttpClient> source, std::optional<std::string> url = {})
      : HttpClientWithProxy(std::move(source), std::move(url), true) {}
  static HttpClientWithProxy new_url(std::shared_ptr<HttpClient> client, std::optional<std::string> url) {
    return HttpClientWithProxy(std::move(client), std::move(url), false);
  }
  HttpResponse send(const HttpRequest& request, std::stop_token stop = {}) const override {
    return client->send(request, stop);
  }
  std::optional<std::string> proxy() const override { return server; }
  std::string user_agent() const override { return client->user_agent(); }
  FakeHttpClient* as_fake() override { return client->as_fake(); }
};
class HttpClientWithUrl {
  std::shared_ptr<HttpClient> client;
  std::string base;

 public:
  HttpClientWithUrl(std::shared_ptr<HttpClient> source, std::string url) : client(std::move(source)) {
    if (!client)
      throw std::invalid_argument("empty HTTP client");
    set_base_url(std::move(url));
  }
  static HttpClientWithUrl new_url(std::shared_ptr<HttpClient> source,
                                   std::string base,
                                   std::optional<std::string> proxy) {
    auto wrapped = HttpClientWithProxy::new_url(std::move(source), std::move(proxy));
    return HttpClientWithUrl(std::make_shared<HttpClientWithProxy>(std::move(wrapped)), std::move(base));
  }
  std::optional<std::string> proxy() const { return client->proxy(); }
  void set_base_url(std::string url) {
    if (!url.starts_with("https://") || url.size() == 8 || url[8] == '/' || url.find_first_of("?#@\\\r\n") != url.npos)
      throw std::invalid_argument("expected HTTPS base URL");
    while (url.ends_with('/'))
      url.pop_back();
    base = std::move(url);
  }
  const std::string& base_url() const { return base; }
  std::string build_url(std::string_view path) const {
    if (path.starts_with("//") || path.find("://") != path.npos || path.find_first_of("\\\r\n") != path.npos)
      throw std::invalid_argument("expected relative URL");
    if (path.starts_with('/'))
      path.remove_prefix(1);
    return base + "/" + std::string(path);
  }
  HttpResponse get(std::string_view path, std::stop_token stop = {}) const {
    return client->get(build_url(path), stop);
  }
};
#ifdef GPUI_HAS_WINDOWS
std::optional<std::string> read_no_proxy_from_env();
class WindowsHttpClient final : public HttpClient {
  std::optional<std::string> server, bypass;

 public:
  WindowsHttpClient() = default;
  explicit WindowsHttpClient(std::optional<std::string> url, std::optional<std::string> exclude = {})
      : server(std::move(url)), bypass(std::move(exclude)) {}
  std::optional<std::string> proxy() const override { return server; }
  HttpResponse send(const HttpRequest&, std::stop_token = {}) const override;
};
inline ImageAssets::Reader http_image_reader(std::shared_ptr<HttpClient> client) {
  if (!client)
    throw std::invalid_argument("empty HTTP client");
  return [client = std::move(client)](std::string_view url, std::stop_token stop) {
    auto result = client->get(std::string(url), stop);
    if (stop.stop_requested())
      return std::vector<unsigned char>{};
    if (result.status != 200)
      throw std::runtime_error("HTTP status " + std::to_string(result.status));
    return std::move(result.bytes);
  };
}
#endif
}  // namespace gpui
