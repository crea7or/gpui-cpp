#pragma once
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
namespace gpui {
inline std::vector<unsigned char> read_limited(std::istream& input, size_t limit) {
  constexpr size_t chunkBytes = 8192;
  std::array<char, chunkBytes> block{};
  std::vector<unsigned char> result;
  for (;;) {
    auto remaining = limit - result.size();
    auto n = std::min(remaining, block.size() - 1) + 1;
    input.read(block.data(), std::streamsize(n));
    auto got = size_t(input.gcount());
    if (got > remaining)
      throw std::length_error("asset exceeds byte limit");
    result.insert(result.end(), block.begin(), std::next(block.begin(), static_cast<std::ptrdiff_t>(got)));
    if (input.bad() || (!input.eof() && input.fail()))
      throw std::runtime_error("asset read");
    if (input.eof())
      return result;
  }
}
inline std::vector<unsigned char> read_asset(const std::filesystem::path& path, size_t limit) {
  if (!std::filesystem::is_regular_file(path))
    throw std::invalid_argument("expected regular file");
  std::ifstream file(path, std::ios::binary);
  return read_limited(file, limit);
}
}  // namespace gpui
