// The translations of the framework's own texts, one table per language
// (i18n_<code>.cc); i18n.cc adds them to the registry.
#pragma once

#include <span>
#include <utility>

namespace af::detail {

std::span<const std::pair<const char*, const char*>> hungarian();

}  // namespace af::detail
