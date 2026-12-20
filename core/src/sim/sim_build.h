#ifndef ECUIO_SIM_BUILD_H
#define ECUIO_SIM_BUILD_H

#include "sim_dids.h"
#include "sim_impl.h"

#include <memory>

namespace ecuio_sim_impl {

/* What both creates take from the URI: its config and its profile's
 * set, held */
struct sim_plan {
    ecuio_sim_config config;
    const ecuio_signal_set_t* set = nullptr;
    ecuio_profile_hold hold;
    ecuio_sim_module_plan modules;
};

ecuio_status_t plan_sim(const char* uri, bool unbound, sim_plan* p);
ecuio_status_t build_sim(sim_plan& p, std::unique_ptr<ecuio_sim>* out);

} // namespace ecuio_sim_impl

#endif /* ECUIO_SIM_BUILD_H */
