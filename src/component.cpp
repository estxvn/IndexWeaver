#include "omp_index/version.hpp"
#include "pawn/event_subscription.hpp"
#include "pawn/pawn_bridge.hpp"

#include <sdk.hpp>
#include <Server/Components/Pawn/pawn.hpp>

#include <optional>

namespace {

using omp_index::Limits;
using omp_index::Status;

struct Setting {
    const char* name;
    std::size_t Limits::* limit;
};

constexpr Setting settings[] = {
    {"omp_index.max_slots", &Limits::slots},
    {"omp_index.max_registries_per_amx", &Limits::registriesPerOwner},
    {"omp_index.max_pairs_per_registry", &Limits::pairsPerRegistry},
    {"omp_index.max_total_pairs", &Limits::pairsTotal},
    {"omp_index.max_batch_rows", &Limits::batchRows},
    {"omp_index.max_requested_bytes", &Limits::requestedBytes}
};

class IndexComponent final : public IComponent, public PawnEventHandler {
public:
    PROVIDE_UID(0x66A7B41CA0D8F3CF);

    ~IndexComponent() override { disconnect(); }

    StringView componentName() const override { return "omp-index"; }

    SemanticVersion componentVersion() const override {
        return {OMP_INDEX_VERSION_MAJOR, OMP_INDEX_VERSION_MINOR, OMP_INDEX_VERSION_PATCH, 0};
    }

    void provideConfiguration(ILogger& logger, IEarlyConfig& config, bool defaults) override {
        try {
            constexpr Limits initial{};
            for (const auto& setting : settings) {
                if (defaults || config.getType(setting.name) == ConfigOptionType_None) {
                    config.setInt(setting.name, static_cast<int>(initial.*(setting.limit)));
                }
            }
        } catch (...) {
            logger.printLn("omp-index: configuration registration failed");
        }
    }

    void onLoad(ICore* core) override {
        core_ = core;
        try {
            Limits limits;
            for (const auto& setting : settings) {
                auto* value = core_->getConfig().getInt(setting.name);
                if (!value || *value <= 0) {
                    core_->printLn("omp-index: expected a positive integer at %s", setting.name);
                    return;
                }
                limits.*(setting.limit) = static_cast<std::size_t>(*value);
            }
            if (!limits.valid()) {
                core_->printLn("omp-index: invalid combination of resource limits");
                return;
            }
            manager_.emplace(limits);
            bridge_.emplace(*manager_);
            core_->printLn("omp-index " OMP_INDEX_VERSION ": loaded");
        } catch (...) {
            disconnect();
            core_->printLn("omp-index: initialization failed");
        }
    }

    void onInit(IComponentList* components) override {
        if (!bridge_) {
            return;
        }
        auto* candidate = components->queryComponent<IPawnComponent>();
        if (!candidate) {
            disconnect();
            core_->printLn("omp-index: Pawn component unavailable");
            return;
        }
        if (!omp_index::pawn::subscribeEvents(pawn_, *candidate, *this)) {
            disconnect();
            core_->printLn("omp-index: Pawn event subscription failed");
        }
    }

    void onFree(IComponent* component) override {
        if (component == pawn_) {
            disconnect();
        }
    }

    // A surviving filterscript has the same AMX and keeps its registries.
    void reset() override {}

    void free() override { delete this; }

    void onAmxLoad(IPawnScript& script) override {
        if (!bridge_) {
            return;
        }
        auto* amx = script.GetAMX();
        Status attached = Status::internal;
        int registered = AMX_ERR_NONE;
        try {
            attached = manager_->attach(amx);
            if (attached == Status::ok) {
                registered = script.Register(omp_index::pawn::native_table(), omp_index::pawn::native_count());
                // A script can reference natives registered by another component.
                if (registered == AMX_ERR_NONE || registered == AMX_ERR_NOTFOUND) {
                    return;
                }
            }
        } catch (...) {
            attached = Status::internal;
        }
        manager_->detach(amx);
        core_->printLn("omp-index: failed to attach Pawn script (status %d, registration %d)",
                       static_cast<int>(attached), registered);
    }

    void onAmxUnload(IPawnScript& script) override {
        if (manager_) {
            manager_->detach(script.GetAMX());
        }
    }

private:
    void disconnect() noexcept {
        if (bridge_) {
            bridge_->close();
        }
        if (pawn_) {
            pawn_->getEventDispatcher().removeEventHandler(this);
            pawn_ = nullptr;
        }
        if (manager_) {
            manager_->close();
        }
        bridge_.reset();
        manager_.reset();
    }

    ICore* core_ = nullptr;
    IPawnComponent* pawn_ = nullptr;
    std::optional<omp_index::Manager> manager_;
    std::optional<omp_index::pawn::Bridge> bridge_;
};

} // namespace

COMPONENT_ENTRY_POINT() {
    try {
        return new IndexComponent();
    } catch (...) {
        return nullptr;
    }
}
