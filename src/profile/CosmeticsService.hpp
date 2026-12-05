#pragma once
// GeoBR 1.18 Estilo: catalog, inventory and equipped style (geobr_cosmetics_state).
#include "../services/CloudService.hpp"
#include <functional>
#include <string>

namespace geobr {
class CosmeticsService final {
public:
    using Done = std::function<void(bool, std::string)>;
    static CosmeticsService* get();
    matjson::Value const& state() const { return m_state; }
    bool owns(std::string const& itemID) const;
    void refresh(Done done = {});
    void buy(matjson::Value const& item, Done done);
    void equip(std::string const& id, Done done);
    void unequip(std::string const& kind, Done done);
    // Staff: unlock_all, lock_all; anyone: reset; owner: prisma_on, prisma_off.
    void admin(std::string const& action, Done done);
private:
    matjson::Value m_state = matjson::Value::object();
    CloudRequest m_request;
    void call(std::string fn, matjson::Value body, Done done);
};
}
