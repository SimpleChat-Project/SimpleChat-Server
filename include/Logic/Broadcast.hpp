#pragma once

#include <cstdint>
#include <functional>
#include <variant>
#include <vector>

namespace Logic {

using BroadcastPredicate = std::function<bool(const uint32_t &)>;

struct BroadcastDirective {
  struct ConversationId {
    uint64_t value;
    operator uint64_t() const { return value; }
  };

  struct UserId {
    uint64_t value;
    operator uint64_t() const { return value; }
  };

  // Using a variant for the target
  std::variant<std::monostate,        // For None
               std::vector<ConversationId>,              // For ToConversation
               std::vector<UserId>, // For ToUserIds
               BroadcastPredicate     // For ToPredicate
               >
      target;
};

} // namespace Logic
