/*
 * Periodic per-flow KPIs (delay, jitter, throughput...) from FlowMonitor.
 *
 * Replaces v199's obtainKPIs() / saveKPIs() and their FlowStatistics arrays.
 * Flows are identified by their destination port, so only the flows
 * registered with RegisterFlow are followed (TCP ACK flows are ignored).
 */

#ifndef SWEETSPOT_FLOW_KPI_MONITOR_H
#define SWEETSPOT_FLOW_KPI_MONITOR_H

#include "ns3/flow-monitor-helper.h"
#include "ns3/flow-monitor.h"
#include "ns3/ipv4-flow-classifier.h"
#include "ns3/node-container.h"
#include "ns3/nstime.h"

#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace sweetspot
{

/// KPIs of a flow in one monitoring interval.
struct IntervalKpi
{
    double delay = std::numeric_limits<double>::quiet_NaN();  ///< average delay [s]; NaN if no packets
    double jitter = std::numeric_limits<double>::quiet_NaN(); ///< average jitter [s]; NaN if no packets
    uint32_t rxPackets = 0;   ///< received packets
    uint32_t lostPackets = 0; ///< lost packets
    uint64_t rxBytes = 0;     ///< received bytes
};

/**
 * Samples FlowMonitor every interval and computes the KPIs of each registered
 * flow over the last interval.
 */
class FlowKpiMonitor
{
  public:
    /**
     * @param verbose verbose level (> 1 prints every sample)
     */
    explicit FlowKpiMonitor(uint32_t verbose = 0);

    /**
     * Install FlowMonitor on some nodes. May be called several times.
     *
     * @param nodes nodes to monitor
     */
    void Install(ns3::NodeContainer nodes);

    /**
     * Follow a flow. The flow number written to the KPI file is the number of
     * flows registered before it.
     *
     * @param destinationPort destination port, unique per flow
     * @param label application label written to the KPI file, e.g. "VoIP_upload"
     * @param staIndex index of the STA running the flow (AssociationTracker)
     * @param isVoip true if this flow's latency should feed the AP controller
     */
    void RegisterFlow(uint16_t destinationPort,
                      const std::string& label,
                      uint32_t staIndex,
                      bool isVoip = true);

    /**
     * Schedule the periodic sampling and, if kpiFileName is not empty, the
     * periodic writing of the KPI file (truncated now).
     *
     * @param firstSample time of the first sample
     * @param interval monitoring interval
     * @param kpiFileName KPI file name; "" for none
     * @param firstSave time of the first write of the KPI file
     */
    void Start(ns3::Time firstSample,
               ns3::Time interval,
               const std::string& kpiFileName,
               ns3::Time firstSave);

    /**
     * @param staIndex STA index
     * @return the KPIs of the first registered flow of the STA in the last
     *         interval, or nullptr if the STA has no registered flow
     */
    const IntervalKpi* GetLastKpiOfSta(uint32_t staIndex) const;

    /**
     * @param staIndex STA index
     * @return the KPIs of all VoIP-marked flows registered for the STA
     */
    std::vector<const IntervalKpi*> GetLastVoipKpisOfSta(uint32_t staIndex) const;

    /// @return the flow monitor
    ns3::Ptr<ns3::FlowMonitor> GetMonitor() const;

    /// @return the flow classifier
    ns3::Ptr<ns3::Ipv4FlowClassifier> GetClassifier();

  private:
    /// A registered flow.
    struct Flow
    {
        uint16_t port;          ///< destination port
        std::string label;      ///< application label
        uint32_t staIndex;      ///< STA index
        bool isVoip = true;     ///< whether this flow feeds the controller
        double acumDelay = 0;   ///< delaySum at the previous sample [s]
        double acumJitter = 0;  ///< jitterSum at the previous sample [s]
        uint32_t acumRxPackets = 0;   ///< rxPackets at the previous sample
        uint32_t acumLostPackets = 0; ///< lostPackets at the previous sample
        uint64_t acumRxBytes = 0;     ///< rxBytes at the previous sample
        IntervalKpi last;             ///< KPIs of the last interval
    };

    /// Update the KPIs of every flow and reschedule.
    void Sample();

    /// Append the last KPIs to the KPI file and reschedule.
    void Save();

    ns3::FlowMonitorHelper m_helper;                       ///< owns the monitor and the classifier
    ns3::Ptr<ns3::FlowMonitor> m_monitor;                  ///< flow monitor
    std::vector<Flow> m_flows;                             ///< registered flows
    std::map<uint16_t, std::size_t> m_byPort;              ///< port -> index in m_flows
    std::map<uint32_t, std::vector<std::size_t>> m_bySta;  ///< STA index -> indices in m_flows
    ns3::Time m_interval;                    ///< monitoring interval
    std::ofstream m_kpiFile;                 ///< KPI file
    uint32_t m_verbose;                      ///< verbose level
};

} // namespace sweetspot

#endif // SWEETSPOT_FLOW_KPI_MONITOR_H
