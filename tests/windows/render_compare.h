#pragma once
#include <gpui/ui.h>

#include <filesystem>
#include <fstream>
#include <map>
namespace reference {
using Images = std::map<std::string, gpui::Bitmap>;
using Set = std::map<std::string, Images>;
struct Finding {
  std::string name, kind;
  bool failed;
  double before = 0, after = 0;
};
inline double difference(const gpui::Image& a, const gpui::Image& b) {
  if (a.width != b.width || a.height != b.height)
    return 1;
  size_t count = 0;
  for (size_t i = 0; i < a.bgra.size(); i += 4)
    count += !std::ranges::equal(std::span(a.bgra).subspan(i, 4), std::span(b.bgra).subspan(i, 4));
  return double(count) / (a.width * a.height);
}
// The report uses generated numeric artifact names. Scene names are data only.
inline std::vector<Finding> compare(const Set& base, const Set& now, double margin, std::filesystem::path folder) {
  std::filesystem::create_directories(folder);
  std::vector<Finding> report;
  for (auto& [platform, images] : base) {
    if (!now.contains(platform)) {
      report.push_back({platform, "missing", true});
      continue;
    }
    auto& current = now.at(platform);
    for (auto& [name, old] : images) {
      auto key = platform + "/" + name;
      if (!current.contains(name)) {
        report.push_back({key, "removed", false});
        continue;
      }
      auto& latest = current.at(name);
      if (auto share = difference(*old, *latest); share > 0) {
        report.push_back({key, "changed", true, 0, share});
        auto save = [&](std::string suffix, const gpui::Image& image) {
          std::ofstream out(folder / (std::to_string(report.size()) + suffix + ".pam"), std::ios::binary);
          out.exceptions(std::ios::badbit | std::ios::failbit);
          out << "P7\nWIDTH " << image.width << "\nHEIGHT " << image.height
              << "\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
          for (size_t i = 0; i < image.bgra.size(); i += 4)
            for (int j : {2, 1, 0, 3})
              out.put(char(image.bgra[i + j]));
        };
        save("-before", *old);
        save("-after", *latest);
      }
    }
    for (auto& [name, _] : current)
      if (!images.contains(name))
        report.push_back({platform + "/" + name, "added", false});
    for (auto& [peer, others] : base)
      if (peer > platform && now.contains(peer)) {
        for (auto& [name, old] : images)
          if (current.contains(name) && others.contains(name) && now.at(peer).contains(name)) {
            double before = difference(*old, *others.at(name)),
                   after = difference(*current.at(name), *now.at(peer).at(name));
            report.push_back({platform + "/" + peer + "/" + name, "pair", after > before + margin, before, after});
          }
      }
  }
  for (auto& [platform, _] : now)
    if (!base.contains(platform))
      report.push_back({platform, "new", false});
  std::ofstream json(folder / "report.json");
  json.exceptions(std::ios::badbit | std::ios::failbit);
  json << "[";
  bool first = true;
  for (auto& f : report) {
    if (!first)
      json << ",";
    first = false;
    json << "{\"name\":\"";
    for (unsigned char c : f.name) {
      constexpr unsigned firstPrintable = 32;
      if (c < firstPrintable) {
        constexpr std::string_view hex = "0123456789abcdef";
        json << "\\u00" << hex.at(c / hex.size()) << hex.at(c % hex.size());
      } else {
        if (c == '"' || c == '\\')
          json << '\\';
        json << c;
      }
    }
    json << "\",\"kind\":\"" << f.kind << "\",\"failed\":" << std::boolalpha << f.failed << ",\"before\":" << f.before
         << ",\"after\":" << f.after << "}";
  }
  json << "]";
  return report;
}
}  // namespace reference
