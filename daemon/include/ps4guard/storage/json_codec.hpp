#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "ps4guard/domain/types.hpp"
#include "ps4guard/storage/state_store.hpp"

namespace ps4guard::codec {

std::string action_to_string(AppPolicyAction action);
bool string_to_action(const std::string& value, AppPolicyAction& out_action);

std::string phase_to_string(SessionPhase phase);
bool string_to_phase(const std::string& value, SessionPhase& out_phase);

std::string audit_type_to_string(AuditEventType type);
bool string_to_audit_type(const std::string& value, AuditEventType& out_type);

nlohmann::json audit_event_to_json(const AuditEvent& ev);
nlohmann::json user_state_to_json(const UserRuntimeState& st);

nlohmann::json policy_to_json(const PolicyConfig& policy);
StoreResult policy_from_json(const nlohmann::json& root, PolicyConfig& out_policy);

nlohmann::json snapshot_to_json(const RuntimeSnapshot& snapshot);
StoreResult snapshot_from_json(const nlohmann::json& root, RuntimeSnapshot& out_snapshot);

}  // namespace ps4guard::codec