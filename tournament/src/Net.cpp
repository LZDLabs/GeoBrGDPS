#include "Net.hpp"
#include <Geode/binding/GJAccountManager.hpp>
using namespace geode::prelude;
using namespace geode::utils::web;

namespace tour {
namespace { matjson::Value s_me; }

void Call::rpc(std::string fn, matjson::Value body, Done done) {
    auto url = Mod::get()->getSettingValue<std::string>("supabase-url") + "/rest/v1/rpc/" + fn;
    auto key = Mod::get()->getSettingValue<std::string>("supabase-publishable-key");
    WebRequest req;
    req.header("apikey", key).header("Content-Type", "application/json").header("Accept", "application/json")
        .userAgent("GeoBR-Tournament/1.0").timeout(asp::Duration::fromSecs(15)).bodyJSON(body);
    m_task.spawn("Copa GeoBR", req.post(url), [done = std::move(done)](WebResponse r) {
        Reply out;
        auto json = r.json();
        if (r.ok() && json.isOk()) { out.ok = true; out.value = json.unwrap(); }
        else {
            if (json.isOk()) for (auto k : {"message", "error", "hint"}) if (auto v = json.unwrap().get(k); v && v.unwrap().isString()) { out.error = v.unwrap().asString().unwrap(); break; }
            if (out.error.empty()) out.error = r.code() == 0 ? "Sem conexao" : fmt::format("Erro do servidor ({})", r.code());
        }
        if (done) done(std::move(out));
    });
}

std::string token() { return Mod::get()->getSavedValue<std::string>("token", ""); }
void setToken(std::string const& t) { Mod::get()->setSavedValue("token", t); if (t.empty()) s_me = matjson::Value(); }
matjson::Value const& me() { return s_me; }
void setMe(matjson::Value v) { s_me = std::move(v); }
bool isStaff() {
    if (!s_me.isObject()) return false;
    auto role = s_me["role"].asString().unwrapOr("player");
    return role == "staff" || role == "owner";
}
std::pair<int, std::string> gdAccount() {
    auto am = GJAccountManager::get();
    if (!am || am->m_accountID <= 0) return {0, ""};
    return {am->m_accountID, std::string(am->m_GJP2)};
}
bool gdpsActive() {
    auto gdps = Loader::get()->getInstalledMod("geobr.gdps");
    if (!gdps || !gdps->isOrWillBeEnabled()) return false;
    return gdps->getSavedValue<std::string>("active-server") == "gdps";
}
std::string categoryName(std::string const& c, std::string const& g) {
    if (c == "gamemode") return "Melhor de " + (g.empty() ? std::string("gamemode") : g);
    if (c == "creator") return "Melhor Creator";
    return "Melhor Jogador";
}
}
