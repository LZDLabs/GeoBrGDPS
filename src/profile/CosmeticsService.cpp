#include "CosmeticsService.hpp"
#include "../models/JsonModelUtils.hpp"
#include "../ui/GeoBRVisuals.hpp"
using namespace geode::prelude;

namespace geobr {

CosmeticsService* CosmeticsService::get() {
    static CosmeticsService instance;
    return &instance;
}

bool CosmeticsService::owns(std::string const& itemID) const {
    if (auto items = m_state.get("items"); items && items.unwrap().isArray())
        for (auto const& it : items.unwrap().asArray().unwrap())
            if (jsonutil::stringOr(it, "id") == itemID) return jsonutil::boolOr(it, "owned");
    return false;
}

void CosmeticsService::call(std::string fn, matjson::Value body, Done done) {
    m_request.rpc(std::move(fn), std::move(body), [this, done](auto r) {
        if (r.success && r.value.isObject()) m_state = r.value;
        if (done) done(r.success, r.success ? std::string() : r.error);
    });
}

void CosmeticsService::refresh(Done done) { call("geobr_cosmetics_state", matjson::Value::object(), std::move(done)); }

void CosmeticsService::buy(matjson::Value const& item, Done done) {
    call("geobr_cosmetic_buy", matjson::makeObject({{"p_item", jsonutil::stringOr(item, "id")}, {"p_request", visual::uuid()},
        {"p_price", jsonutil::integerOr(item, "price")}}), std::move(done));
}

void CosmeticsService::equip(std::string const& id, Done done) { call("geobr_cosmetic_equip", matjson::makeObject({{"p_item", id}}), std::move(done)); }
void CosmeticsService::unequip(std::string const& kind, Done done) { call("geobr_cosmetic_unequip", matjson::makeObject({{"p_kind", kind}}), std::move(done)); }
void CosmeticsService::admin(std::string const& action, Done done) { call("geobr_cosmetic_admin", matjson::makeObject({{"p_action", action}}), std::move(done)); }

} // namespace geobr
