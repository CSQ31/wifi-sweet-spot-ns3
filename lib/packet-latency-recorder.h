/*
 * Per-packet application-layer latency recorder using ns-3's built-in
 * SeqTsSizeHeader and PacketSink::RxWithSeqTsSize trace.
 *
 * Computes accurate mean, P95, P99, mean inter-packet jitter, threshold
 * violation rates (>4 ms, >30 ms), and estimated packet loss (from sequence
 * numbers) over the post-warmup measurement window.
 */

#ifndef SWEETSPOT_PACKET_LATENCY_RECORDER_H
#define SWEETSPOT_PACKET_LATENCY_RECORDER_H

#include "ns3/address.h"
#include "ns3/application.h"
#include "ns3/packet.h"
#include "ns3/ptr.h"
#include "ns3/seq-ts-size-header.h"

#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace sweetspot
{

/// Summary statistics for one recorded flow (computed over received packets).
struct PacketFlowSummary
{
    uint64_t rxPackets = 0;
    uint64_t expectedPackets = 0; ///< derived from sequence numbers in measurement window
    double lossRatePct = 0.0;
    double meanDelayMs = 0.0;
    double p95DelayMs = 0.0;
    double p99DelayMs = 0.0;
    double jitterMs = 0.0;
    double over4msPct = 0.0;
    double over30msPct = 0.0;
};

/**
 * Attaches to PacketSink applications (with EnableSeqTsSizeHeader = true) to
 * record per-packet one-way latency to CSV and compute summary statistics.
 */
class PacketLatencyRecorder
{
  public:
    /**
     * @param csvFileName output CSV path (empty string disables CSV output)
     * @param warmupSeconds packets received before this time are ignored [s]
     */
    PacketLatencyRecorder(const std::string& csvFileName, double warmupSeconds);

    /**
     * Connect to a PacketSink's RxWithSeqTsSize trace.
     *
     * @param sinkApp PacketSink application (must have EnableSeqTsSizeHeader = true)
     * @param flowLabel label written into the CSV and used as key in summaries
     */
    void AttachToSink(ns3::Ptr<ns3::Application> sinkApp, const std::string& flowLabel);

    /**
     * Compute summary statistics for all attached flows.
     *
     * @return map from flowLabel to PacketFlowSummary
     */
    std::map<std::string, PacketFlowSummary> ComputeSummaries() const;

    /**
     * Compute merged-packet summary statistics across all flows whose label
     * matches the given predicate (exact pooled percentiles, not averages of
     * per-flow percentiles).
     *
     * @param groups map from groupName to list of flowLabels to pool together
     * @return map from groupName to PacketFlowSummary
     */
    std::map<std::string, PacketFlowSummary> ComputeGroupedSummaries(
        const std::map<std::string, std::vector<std::string>>& groups) const;

    /// Flush the CSV file if open.
    void Flush();

  private:
    struct FlowData
    {
        std::vector<double> delaysMs;
        double lastDelayMs = -1.0;
        double jitterSumMs = 0.0;
        uint64_t jitterSamples = 0;
        uint64_t over4ms = 0;
        uint64_t over30ms = 0;
        bool hasSeq = false;
        uint64_t minSeq = 0;
        uint64_t maxSeq = 0;
    };

    void OnRx(std::string flowLabel,
              ns3::Ptr<const ns3::Packet> packet,
              const ns3::Address& from,
              const ns3::Address& localAddress,
              const ns3::SeqTsSizeHeader& header);

    std::ofstream m_csv;
    double m_warmupSeconds = 0.0;
    std::map<std::string, FlowData> m_flows;
};

} // namespace sweetspot

#endif // SWEETSPOT_PACKET_LATENCY_RECORDER_H
