#pragma once

#include <string>

#include "ps4guard/domain/types.hpp"
#include "ps4guard/hal/system_hal.hpp"

namespace ps4guard {

enum class StoreStatus {
    Ok,
    NotFound,
    IoError,
    ParseError,
    UnsupportedSchema
};

struct StoreResult {
    StoreStatus status = StoreStatus::Ok;
    std::string error;

    bool ok() const { return status == StoreStatus::Ok; }
};

// Persists parent policies and runtime enforcement state into separate JSON files
// via ISystemHal::atomic_write_file so policy data is isolated from frequent state flushes.
class StateStore {
public:
    static constexpr std::uint32_t kSupportedSchemaVersion = 1;

    StateStore(ISystemHal& hal, std::string policy_path, std::string state_path);

    StoreResult save_policy(const PolicyConfig& policy);
    StoreResult load_policy(PolicyConfig& out_policy) const;

    StoreResult save_runtime_snapshot(const RuntimeSnapshot& snapshot);
    StoreResult load_runtime_snapshot(RuntimeSnapshot& out_snapshot) const;

    const std::string& policy_path() const { return policy_path_; }
    const std::string& state_path() const { return state_path_; }

private:
    ISystemHal& hal_;
    std::string policy_path_;
    std::string state_path_;
};

}  // namespace ps4guard