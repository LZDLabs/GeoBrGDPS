#pragma once
// Copa GeoBR: Supabase RPCs (public key only; the server checks everything).
#include <Geode/Geode.hpp>
#include <Geode/utils/web.hpp>
#include <functional>
#include <memory>

namespace tour {
struct Reply { bool ok = false; matjson::Value value; std::string error; };
using Done = std::function<void(Reply)>;
// One in-flight call per Call object; destroying it drops the callback.
class Call {
public:
    void rpc(std::string fn, matjson::Value body, Done done);
    void cancel() { m_task.cancel(); }
private:
    geode::async::TaskHolder<geode::utils::web::WebResponse> m_task;
};
std::string token();
void setToken(std::string const&);
matjson::Value const& me();
void setMe(matjson::Value);
bool isStaff();
// GD account of the GDPS (accountID, gjp2) or {0, ""} when not logged in.
std::pair<int, std::string> gdAccount();
bool gdpsActive();
std::string categoryName(std::string const& category, std::string const& gamemode);
}
