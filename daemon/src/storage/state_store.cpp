#include "ps4guard/storage/state_store.hpp"

#include <nlohmann/json.hpp>
#include <utility>

#include "ps4guard/storage/json_codec.hpp"

namespace ps4guard {

StateStore::StateStore(ISystemHal& hal, std::string policy_path, std::string state_path)
    : hal_(hal), policy_path_(std::move(policy_path)), state_path_(std::move(state_path)) {}

StoreResult StateStore::save_policy(const PolicyConfig& policy) {
    const nlohmann::json root = codec::policy_to_json(policy);
    if (!hal_.atomic_write_file(policy_path_, root.dump(2))) {
        return StoreResult{StoreStatus::IoError, "Failed to atomically write policy file"};
    }
    return StoreResult{StoreStatus::Ok, ""};
}

StoreResult StateStore::load_policy(PolicyConfig& out_policy) const {
    std::string raw;
    if (!hal_.read_file(policy_path_, raw)) {
        return StoreResult{StoreStatus::NotFound, "Policy file not found"};
    }

    try {
        const nlohmann::json root = nlohmann::json::parse(raw);
        return codec::policy_from_json(root, out_policy);
    } catch (const nlohmann::json::exception& ex) {
        return StoreResult{StoreStatus::ParseError, ex.what()};
    }
}

StoreResult StateStore::save_runtime_snapshot(const RuntimeSnapshot& snapshot) {
    const nlohmann::json root = codec::snapshot_to_json(snapshot);
    // Compact JSON minimizes PS4 HDD write size and serialization overhead.
    if (!hal_.atomic_write_file(state_path_, root.dump())) {
        return StoreResult{StoreStatus::IoError, "Failed to atomically write state file"};
    }
    return StoreResult{StoreStatus::Ok, ""};
}

StoreResult StateStore::load_runtime_snapshot(RuntimeSnapshot& out_snapshot) const {
    std::string raw;
    if (!hal_.read_file(state_path_, raw)) {
        return StoreResult{StoreStatus::NotFound, "State file not found"};
    }

    try {
        const nlohmann::json root = nlohmann::json::parse(raw);
        return codec::snapshot_from_json(root, out_snapshot);
    } catch (const nlohmann::json::exception& ex) {
        return StoreResult{StoreStatus::ParseError, ex.what()};
    }
}

}  // namespace ps4guard