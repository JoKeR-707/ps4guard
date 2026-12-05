#pragma once

#include <string>

namespace ps4guard::sfo {

struct SfoMetadata {
    std::string title_id;
    std::string title;
    std::string category;
};

// Safely parses a Sony PlayStation param.sfo binary blob ("\0PSF") with strict bounds checks.
// Returns true if the header is valid and at least TITLE or TITLE_ID was extracted.
bool parse_param_sfo(const std::string& raw_bytes, SfoMetadata& out_meta);

}  // namespace ps4guard::sfo
