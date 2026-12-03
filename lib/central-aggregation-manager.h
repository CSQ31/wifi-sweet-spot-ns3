/*
 * Central controller loop: every interval, for each AP, feed the latency of
 * its VoIP STAs to the AP's AmpduController and apply the new maximum A-MPDU
 * size to the AP (and optionally to its non-VoIP STAs).
 *
 * Replaces v199's adjustAMPDU().
 */

#ifndef SWEETSPOT_CENTRAL_AGGREGATION_MANAGER_H
#define SWEETSPOT_CENTRAL_AGGREGATION_MANAGER_H

#include "ampdu-actuator.h"
#include "ampdu-controller.h"
#include "association-tracker.h"
#include "flow-kpi-monitor.h"

#include "ns3/nstime.h"

#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sweetspot
{

/**
 * Runs one AmpduController per AP.
 */
class CentralAggregationManager
{
  public:
    /// Creates the controller of one AP.
    using ControllerFactory = std::function<std::unique_ptr<AmpduController>()>;

    /**
     * @param tracker association state (APs must already be added)
     * @param kpis per-flow KPIs
     * @param factory creates one controller per AP
     * @param verbose verbose level (> 0 prints every decision)
     */
    CentralAggregationManager(AssociationTracker& tracker,
                              FlowKpiMonitor& kpis,
                              ControllerFactory factory,
                              uint32_t verbose = 0);

    /**
     * @param enable also apply the AP's size to its associated non-VoIP STAs
     *               (default true, as v199)
     */
    void SetControlStas(bool enable);

    /**
     * @param acs access categories changed in APs and STAs (default AC_MASK_ALL, as v199)
     */
    void SetAcMask(uint8_t acs);

    /**
     * Schedule the control loop.
     *
     * @param first time of the first decision
     * @param interval control interval
     * @param ampduFileName file where every decision is logged (truncated now); "" for none
     */
    void Start(ns3::Time first, ns3::Time interval, const std::string& ampduFileName);

    /**
     * @param apIndex AP index
     * @return the controller of the AP
     */
    AmpduController& GetController(uint32_t apIndex);

  private:
    /// Run the controller of every AP and reschedule.
    void Tick();

    AssociationTracker& m_tracker;                            ///< association state
    FlowKpiMonitor& m_kpis;                                   ///< per-flow KPIs
    std::vector<std::unique_ptr<AmpduController>> m_controllers; ///< one per AP
    bool m_controlStas = true;                                ///< see SetControlStas
    uint8_t m_acs = AC_MASK_ALL;                              ///< see SetAcMask
    ns3::Time m_interval;                                     ///< control interval
    std::ofstream m_ampduFile;                                ///< decision log
    uint32_t m_verbose;                                       ///< verbose level
};

} // namespace sweetspot

#endif // SWEETSPOT_CENTRAL_AGGREGATION_MANAGER_H
