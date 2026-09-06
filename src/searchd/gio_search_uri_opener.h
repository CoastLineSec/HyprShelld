#pragma once

#include "search_uri_opener.h"

namespace HyprShelld::Searchd {

class GioSearchUriOpener final : public SearchUriOpener {
public:
  [[nodiscard]] SearchUriOpenStatus open(const QUrl &uri) override;
  [[nodiscard]] SearchUriOpenStatus reveal(const QUrl &uri) override;
};

} // namespace HyprShelld::Searchd
