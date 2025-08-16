#ifndef RPCS_H
#define RPCS_H
// ./chord 127.0.0.1 5057 & ./chord 127.0.0.1 5058 & ./chord 127.0.0.1 5059 & ./chord 127.0.0.1 5060 & ./chord 127.0.0.1 5061 & ./chord 127.0.0.1 5062 & ./chord 127.0.0.1 5063 & ./chord 127.0.0.1 5064 &
// pkill -f chord
// /Users/wuhuayo/Desktop/distributed_systems/.venv/bin/python /Users/wuhuayo/Desktop/distributed_systems/chord-part-1/test_scripts/test_part_1.py
// make clean
// make

#include "chord.h"
#include "rpc/client.h"
#include <array>  // 使用 std::array
#include <vector> 

/*
如何避免共享狀態的問題：狀態的本地化
在每個節點中，我們必須確保所有變數都是本地的，並且不會直接共享給其他節點。這種設計符合分散式系統的原則。
每個節點的程式中，只有本地的 self、succ 和 pred。
通訊只能透過 RPC*/
const uint64_t RING_SIZE = (1UL << 32);

Node self, successor, predecessor;
int next = 0;
bool finger_table_initialized = false; 
const int FINGER_TABLE_SIZE = 4;       // Number of active entries
const int ID_SPACE_SIZE = 32;          // Size of identifier space
const int SUCCESSOR_LIST_SIZE = 4;     // Maximum number of successors on list
// 定義一個大小為 4 的 finger table
std::vector<int> finger_offsets = {2, 10, 20, 28};
std::vector<Node> finger(FINGER_TABLE_SIZE);
std::vector<Node> successor_list;


Node find_successor(uint64_t id);
Node get_info() { return self; } // Do not modify this line.
Node get_predecessor() { return predecessor; }
void check_predecessor();

bool node_exists_in_list(const Node& node, const std::vector<Node>& node_list);

struct FingerEntry {
    uint64_t start;  // 開始的 ID 範圍
    Node node;       // 此範圍對應的節點
};
std::vector<FingerEntry> finger_table(4);  // 定義一個大小為 4 的 finger table

// 判斷一個節點是否位於環形區間內（考慮環繞的情況）
bool is_between(uint64_t start, uint64_t id, uint64_t end) {
    if (start < end) {
        return id > start && id <= end;
    } else {
        return id > start || id <= end;
    }
}


// 把新的 successor 加到 successor list 中
// 確保列表中不會有重複的節點，並保持列表大小在允許範圍內
void add_to_successor_list(const Node& successor) {
    // 如果節點是自己或已經存在於列表中，就不用再加入
    if (successor.id == self.id || node_exists_in_list(successor, successor_list)) {
        return;
    }

    // 根據 ID 排序，找出應該插入的位置
    auto it = successor_list.begin();
    while (it != successor_list.end() && is_between(self.id, it->id, successor.id)) {
        ++it; 
    }
    // 在正確位置插入新的 successor
    successor_list.insert(it, successor); 

    // 如果列表超過最大大小，移除最遠的節點
    if (successor_list.size() > SUCCESSOR_LIST_SIZE) {
        successor_list.pop_back();
    }
}
// 遍歷 finger table，將可達的節點加入到 successor list 中
void add_new_nodes_to_successor_list() {
    // 遍歷 finger table 中的每個節點
    for (const Node& finger_node : finger) {
        if (!finger_node.ip.empty()) {
            try {
                rpc::client finger_client(finger_node.ip, finger_node.port);
                finger_client.call("get_info");
                add_to_successor_list(finger_node);
            } catch (...) {
                continue;
            }
        }
    }
}

// 檢查指定的節點是否已存在於 successor list 中
// 逐一遍歷 successor list，根據節點的 ID 進行比對
bool node_exists_in_list(const Node& node, const std::vector<Node>& node_list) {
    for (const auto& n : node_list) {
        // 如果找到一個節點的 ID 與目標節點的 ID 相符，返回 true
        if (n.id == node.id) {
            return true;
        }
    }
    // 如果遍歷完所有節點都沒有找到，返回 false
    return false;
}
// 把已經斷線的node移除
void remove_node_from_successor_list(const Node& node) {
    successor_list.erase(std::remove_if(successor_list.begin(), successor_list.end(),
        [&node](const Node& n) { return n.id == node.id; }), successor_list.end());
}

// 從 finger table 中移除故障節點，將其設為當前節點（self）
// 注意：這是一種暫時性的處理方式，後續的 stabilize 和 fix fingers 操作
// 將會自動修復 finger table 中的正確節點資訊
void remove_node_from_finger_table(const Node& node) {
    // 遍歷 finger table 的每個 entry
    for (auto& finger_entry : finger) {
        // 如果找到與指定節點 ID 匹配的 entry
        if (finger_entry.id == node.id) {
            // 將該 entry 設置為當前節點（self），作為占位符
            finger_entry = self;
        }
    }
}

// 找最接近的pred
Node closest_preceding_node(uint64_t id) {
    for (int i = FINGER_TABLE_SIZE-1; i > 0; i--) {
        if (!finger[i].ip.empty() && is_between(self.id, finger[i].id, id)) {
            return finger[i];
        }
    }
    return successor;
}
void create() {
    predecessor.ip = "";
    successor = self; // 初始化 successor 為自己
    std::cout << "Chord ring created with node ID: " << self.id 
              << ", port: " << self.port << std::endl;
    finger.clear();
    finger.resize(FINGER_TABLE_SIZE, self);
    finger_table_initialized = true;
    // std::cout << "----- 初始化 Finger Table 結束 -----\n\n" << std::endl;
}
// 初始化此人的finger table使用合適的 successor
void join(Node n) {
    try {
        predecessor.ip = "";
        rpc::client client(n.ip, n.port);
        successor = client.call("find_successor", self.id).as<Node>();
        successor_list.clear();
        successor_list.push_back(successor);
        finger.clear();
        finger.resize(FINGER_TABLE_SIZE);
        for (int i = 0; i < FINGER_TABLE_SIZE; i++) {
            uint64_t finger_id = (self.id + (1ULL << finger_offsets[i])) % (1ULL << ID_SPACE_SIZE);
            finger[i] = find_successor(finger_id);
        }
        finger_table_initialized = true;
    } catch (const std::exception &e) {
        std::cerr << "Error in join: " << e.what() << std::endl;
    }
}
// 找到給定 ID 的 successor
Node find_successor(uint64_t id) {
    std::unordered_set<uint64_t> visited_nodes;  // 用來記錄已訪問的節點，避免無窮遞迴
    try {
        if (is_between(self.id, id, successor.id) || id == successor.id) {
            return successor; // 如果 ID 落在當前節點與 successor 之間，直接返回
        } else {
            Node n = closest_preceding_node(id); // 找到距離 ID 最近的節點
            if (n.id == self.id) {
                std::cerr << "Infinite Loop detected in find_successor." << std::endl;
                return self;  // 如果發現遞迴，則返回自己作為防禦措施
            }
            if (visited_nodes.find(n.id) != visited_nodes.end()) {
                std::cerr << "Error: Loop detected in find_successor, node " << n.id << " already visited." << std::endl;
                return self;  // 如果發現遞迴，則返回自己作為防禦措施
            }
            visited_nodes.insert(n.id);

            rpc::client client(n.ip, n.port); // 建立 RPC 客戶端 
            client.call("get_info"); // 確保目標節點在線
            return client.call("find_successor", id).as<Node>(); // 遞迴調用
        }
    } catch (std::exception &e) {
        std::cerr << "Error in find_successor with direct successor: " << e.what() << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    }
    // 如果直接查找失敗，嘗試從 finger table 或 successor list 找到可用的 successor
    for (auto it = finger.rbegin(); it != finger.rend(); ++it) {
        const Node& finger_entry = *it;
        if (finger_entry.id != self.id && visited_nodes.find(finger_entry.id) == visited_nodes.end()) {
            try {
                rpc::client backup_client(finger_entry.ip, finger_entry.port);
                backup_client.call("get_info");
                return backup_client.call("find_successor", id).as<Node>();
            } catch (...) {
                continue; // 如果這個 finger entry 不可用，跳過
            }
        }
    }
    // 如果 finger table 都失敗，從 successor list 找到候選節點
    for (const auto& backup_successor : successor_list) {
        if (visited_nodes.find(backup_successor.id) == visited_nodes.end()) {
            try {
                rpc::client backup_client(backup_successor.ip, backup_successor.port);
                backup_client.call("get_info");
                return backup_client.call("find_successor", id).as<Node>();
            } catch (...) {
                continue;
            }
        }
    }

    return self;
}

// s告知n, n會假設自己就是s的pred
void notify(Node n) {
    if (predecessor.ip.empty() || (is_between(predecessor.id, n.id, self.id))) {
        predecessor = n;
        std::cout << "Updated predecessor to node ID: " << self.id << " with " << n.id << std::endl;
    }
}
// 保持節點穩定，檢查 successor 和更新 successor list
// 定期看successor的predcessor
void stabilize() {
    check_predecessor();  // 確認 predecessor 是否仍然在線
    try {
        if (successor.ip.empty() || successor.port == 0) return;
        rpc::client client(successor.ip, successor.port);
        try {
            client.call("get_info");  // 問 successor 它的 predecessor 是誰
        } catch (...) {
            std::cerr << self.id << " detecting successor " << successor.id << " is unreachable." << std::endl;
            remove_node_from_successor_list(successor);
            remove_node_from_finger_table(successor);
            bool successor_found = false;
            std::cerr << "The remove has ended" << std::endl;
            while (!successor_list.empty()) {
                Node candidate = successor_list.front();
                successor_list.erase(successor_list.begin());
                try {
                    rpc::client new_client(candidate.ip, candidate.port);
                    new_client.call("get_info");
                    successor = candidate;
                    successor_found = true;
                    break;
                } catch (...) {
                    remove_node_from_finger_table(candidate);
                }
            }
            if (!successor_found) {
                successor = self;
                return;
            }
        }

        Node x = client.call("get_predecessor").as<Node>();
        if (!x.ip.empty() && is_between(self.id, x.id, successor.id)) {
            successor = x;
        }
        add_to_successor_list(successor);
        // 確定successor以後，告知s 我n的存在
        rpc::client successor_client(successor.ip, successor.port);
        successor_client.call("notify", self);
        add_new_nodes_to_successor_list();
    } catch (std::exception &e) {
        std::cerr << "Error in stabilize: " << e.what() << std::endl;
    }
}

// 修正 Finger Table 的每一個 entry，找到對應的 successor
void fix_finger_table() {
    try {
        if (!finger_table_initialized) return;

        uint64_t find_id = (self.id + (1ULL << finger_offsets[next])) % (1ULL << ID_SPACE_SIZE);
        finger[next] = find_successor(find_id);
        next = next + 1;
        if (next > FINGER_TABLE_SIZE - 1) next = 0;
    } catch (std::exception &e) {
        std::cerr << "Error in fix_finger_table: " << e.what() << std::endl;
    }
}

// 確定pred是否還存活著
void check_predecessor() {
    try {
        rpc::client client(predecessor.ip, predecessor.port);
        Node n = client.call("get_info").as<Node>();
    } catch (std::exception &e) {
        predecessor.port = 0;
        predecessor.ip = "";
    }
}

void register_rpcs() {
  add_rpc("get_info", &get_info); // Do not modify this line.
  add_rpc("create", &create);
  add_rpc("join", &join);
  add_rpc("find_successor", &find_successor);
  add_rpc("get_predecessor", &get_predecessor);
  add_rpc("notify", &notify);
}
void register_periodics() {
  add_periodic(stabilize);
  add_periodic(fix_finger_table);
}
#endif /* RPCS_H */
