// Simple subscription index mapping conversations <-> users.
#pragma once

#include <algorithm>
#include <cstdint>
#include <gtl/phmap.hpp>
#include <vector>

class ChannelManager {
public:
  // 替换某用户的订阅集合。
  void replace_subscriptions(uint64_t user_id,
                             const std::vector<uint64_t> &conversation_ids) {
    unsubscribe_all(user_id);
    user_to_convos_[user_id] = conversation_ids;
    for (const auto &cid : conversation_ids) {
      convo_to_users_[cid].push_back(user_id);
    }
  }

  // 增量添加订阅。
  void join_conversations(uint64_t user_id,
                          const std::vector<uint64_t> &conversation_ids) {
    auto &list = user_to_convos_[user_id];
    for (const auto &cid : conversation_ids) {
      if (std::find(list.begin(), list.end(), cid) == list.end()) {
        list.push_back(cid);
        convo_to_users_[cid].push_back(user_id);
      }
    }
  }

  // 增量移除订阅。
  void leave_conversations(uint64_t user_id,
                           const std::vector<uint64_t> &conversation_ids) {
    if (auto it = user_to_convos_.find(user_id); it != user_to_convos_.end()) {
      auto &list = it->second;
      for (const auto &cid : conversation_ids) {
        list.erase(std::remove(list.begin(), list.end(), cid), list.end());
        if (auto it2 = convo_to_users_.find(cid); it2 != convo_to_users_.end()) {
          auto &users = it2->second;
          users.erase(std::remove(users.begin(), users.end(), user_id),
                      users.end());
        }
      }
    }
  }

  // 移除某用户的全部订阅。
  void unsubscribe_all(uint64_t user_id) {
    if (auto it = user_to_convos_.find(user_id); it != user_to_convos_.end()) {
      for (const auto &cid : it->second) {
        if (auto it2 = convo_to_users_.find(cid); it2 != convo_to_users_.end()) {
          auto &users = it2->second;
          users.erase(std::remove(users.begin(), users.end(), user_id),
                      users.end());
        }
      }
      user_to_convos_.erase(it);
    }
  }

  // 获取某会话的订阅用户。
  const std::vector<uint64_t> &get_subscribers(uint64_t conversation_id) {
    if (auto it = convo_to_users_.find(conversation_id);
        it != convo_to_users_.end()) {
      return it->second;
    }
    static const std::vector<uint64_t> empty;
    return empty;
  }

private:
  gtl::flat_hash_map<uint64_t, std::vector<uint64_t>> convo_to_users_;
  gtl::flat_hash_map<uint64_t, std::vector<uint64_t>> user_to_convos_;
};
