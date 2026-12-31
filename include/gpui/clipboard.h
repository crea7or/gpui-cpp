#pragma once
#include <gpui/desktop.h>
#include <gpui/graphics.h>

#include <variant>
namespace gpui {
class ClipboardString {
  std::string value;
  std::optional<std::string> metadata;

 public:
  explicit ClipboardString(std::string text, std::optional<std::string> data = {})
      : value(std::move(text)), metadata(std::move(data)) {}
  const std::string& text() const { return value; }
  std::string into_text() && { return std::move(value); }
  const auto& metadata_json() const { return metadata; }
  ClipboardString& with_json_metadata(std::string encoded) {
    metadata = std::move(encoded);
    return *this;
  }
  // GPUI uses SeaHash 4.1 on the Rust string byte stream (UTF-8 followed
  // by FF). Only used to associate clipboard metadata with the same text.
  static uint64_t text_hash(std::string_view text) {
    auto mix = [](uint64_t x) {
      constexpr uint64_t k = 0x6eed0e9da4d94a4fULL;
      x *= k;
      return (x ^ ((x >> 32) >> (x >> 60))) * k;
    };
    uint64_t lanes[] = {0x16f11fe89b0d677cULL, 0xb480a793d8e6c86cULL, 0x6fe2e5aaf078ebc9ULL, 0x14f994a4c5259381ULL};
    size_t lane = 0;
    uint64_t word = 0;
    unsigned shift = 0;
    auto push = [&](unsigned char byte) {
      word |= uint64_t(byte) << shift;
      shift += 8;
      if (shift == 64) {
        lanes[lane] = mix(lanes[lane] ^ word);
        lane = (lane + 1) % 4;
        word = shift = 0;
      }
    };
    for (auto c : text)
      push(static_cast<unsigned char>(c));
    push(255);
    if (shift)
      lanes[lane] = mix(lanes[lane] ^ word);
    return mix(lanes[0] ^ lanes[1] ^ lanes[2] ^ lanes[3] ^ (uint64_t(text.size()) + 1));
  }
};
class ClipboardItem {
 public:
  using Entry = std::variant<ClipboardString, Bitmap, std::vector<std::string>>;

 private:
  std::vector<Entry> data;

 public:
  explicit ClipboardItem(std::vector<Entry> entries) : data(std::move(entries)) {}
  static ClipboardItem new_string(std::string value) { return ClipboardItem({ClipboardString(std::move(value))}); }
  static ClipboardItem new_string_with_metadata(std::string text, std::string metadata) {
    return ClipboardItem({ClipboardString(std::move(text), std::move(metadata))});
  }
  static ClipboardItem new_string_with_json_metadata(std::string text, std::string encoded) {
    return new_string_with_metadata(std::move(text), std::move(encoded));
  }
  static ClipboardItem new_image(Bitmap image) {
    if (!image)
      throw std::invalid_argument("empty clipboard image");
    return ClipboardItem({std::move(image)});
  }
  const auto& entries() const { return data; }
  auto into_entries() && { return std::move(data); }
  std::optional<std::string> text() const {
    std::optional<std::string> result;
    for (auto& entry : data)
      if (auto s = std::get_if<ClipboardString>(&entry)) {
        if (!result)
          result.emplace();
        *result += s->text();
      }
    return result;
  }
  std::optional<std::string> metadata() const {
    if (data.size() == 1)
      if (auto s = std::get_if<ClipboardString>(&data.front()))
        return s->metadata_json();
    return {};
  }
  static std::optional<ClipboardItem> from_native(ClipboardData input) {
    std::vector<Entry> entries;
    if (!input.text.empty() || input.metadata)
      entries.emplace_back(ClipboardString(std::move(input.text), std::move(input.metadata)));
    if (!input.paths.empty())
      entries.emplace_back(std::move(input.paths));
    if (input.image)
      entries.emplace_back(std::move(input.image));
    if (entries.empty())
      return std::nullopt;
    return ClipboardItem(std::move(entries));
  }
  ClipboardData native() const {
    ClipboardData result{text().value_or(""), {}, {}, metadata()};
    for (auto& entry : data) {
      if (auto image = std::get_if<Bitmap>(&entry); image && !result.image)
        result.image = *image;
      if (auto paths = std::get_if<std::vector<std::string>>(&entry))
        result.paths.insert(result.paths.end(), paths->begin(), paths->end());
    }
    return result;
  }
};
// Try the next advertised representation when a producer supplies invalid bytes.
template <class Read>
Bitmap preferred_clipboard_image(const ClipboardImagePreferences& preferences, Read&& read) {
  for (auto format : preferences.formats()) {
    try {
      if (auto image = read(format))
        return image;
    } catch (const std::runtime_error&) {
    } catch (const std::invalid_argument&) {
    } catch (const std::length_error&) {}
  }
  return {};
}
#ifdef GPUI_HAS_WINDOWS
ClipboardData read_native_clipboard(const DesktopWindow&, const ClipboardImagePreferences&);
// Own all prepared Win32 handles until a receiver accepts each one.
class ClipboardPacket {
  struct Release {
    void operator()(void*) const noexcept;
  };
  std::map<unsigned, std::unique_ptr<void, Release>> formats;

 public:
  explicit ClipboardPacket(const ClipboardData&);
  bool contains(unsigned format) const { return formats.contains(format); }
  size_t size() const { return formats.size(); }
  ClipboardData read(bool images = true) const;
  // A true return transfers the HGLOBAL to the receiver.
  void transfer(const std::function<bool(unsigned, void*)>& accept);
};
#endif
}  // namespace gpui
