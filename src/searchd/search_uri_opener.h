#pragma once

#include <QUrl>

namespace HyprShelld::Searchd {

enum class SearchUriOpenStatus {
  Accepted,
  HandlerUnavailable,
  Rejected,
};

class SearchUriOpener {
public:
  virtual ~SearchUriOpener() = default;

  // Implementations receive only a complete, already validated HTTPS or file
  // URI. They must never reinterpret it as a command or argument vector.
  [[nodiscard]] virtual SearchUriOpenStatus open(const QUrl &uri) = 0;
  [[nodiscard]] virtual SearchUriOpenStatus reveal(const QUrl &uri) = 0;
};

} // namespace HyprShelld::Searchd
