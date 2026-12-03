#include "packet-latency-recorder.h"

#include "ns3/abort.h"
#include "ns3/callback.h"
#include "ns3/packet-sink.h"
#include "ns3/simulator.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>

using namespace ns3;

namespace sweetspot
{

namespace
{

double
Percentile(std::vector<double>& sorted, double p)
{
    if (sorted.empty())
    {
        return 0.0;
    }
    const double idx = p * static_cast<double>(sorted.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(idx));
    const std::size_t hi = static_cast<std::size_t>(std::ceil(idx));
    if (lo == hi)
    {
        return sorted[lo];
    }
    const double frac = idx - static_cast<double>(lo);
    return sorted[lo] * (1.0 - frac) + sorted[hi] * frac;
}

} // namespace

PacketLatencyRecorder::PacketLatencyRecorder(const std::string& csvFileName, double warmupSeconds)
    : m_warmupSeconds(warmupSeconds)
{
    if (!csvFileName.empty())
    {
        m_csv.open(csvFileName, std::ofstream::out | std::ofstream::trunc);
        NS_ABORT_MSG_IF(!m_csv.is_open(),
                        "[PacketLatencyRecorder] failed to open " << csvFileName);
        m_csv << "flow,seq,tx_s,rx_s,delay_ms,size_bytes\n";
    }
}

void
PacketLatencyRecorder::AttachToSink(Ptr<Application> sinkApp, const std::string& flowLabel)
{
    Ptr<PacketSink> sink = DynamicCast<PacketSink>(sinkApp);
    NS_ABORT_MSG_IF(!sink,
                    "[PacketLatencyRecorder] application for " << flowLabel
                                                               << " is not a PacketSink");
    m_flows[flowLabel]; // ensure entry exists even if 0 packets arrive
    bool ok = sink->TraceConnect("RxWithSeqTsSize",
                                 flowLabel,
                                 MakeCallback(&PacketLatencyRecorder::OnRx, this));
    NS_ABORT_MSG_IF(!ok,
                    "[PacketLatencyRecorder] failed to connect RxWithSeqTsSize for " << flowLabel);
}

void
PacketLatencyRecorder::OnRx(std::string flowLabel,
                            Ptr<const Packet> /*packet*/,
                            const Address& /*from*/,
                            const Address& /*localAddress*/,
                            const SeqTsSizeHeader& header)
{
    const double rxSec = Simulator::Now().GetSeconds();
    if (rxSec < m_warmupSeconds)
    {
        return;
    }
    const double txSec = header.GetTs().GetSeconds();
    const double delayMs = (rxSec - txSec) * 1000.0;
    const uint64_t seq = header.GetSeq();

    FlowData& data = m_flows[flowLabel];
    data.delaysMs.push_back(delayMs);
    if (data.lastDelayMs >= 0.0)
    {
        data.jitterSumMs += std::abs(delayMs - data.lastDelayMs);
        ++data.jitterSamples;
    }
    data.lastDelayMs = delayMs;

    if (delayMs > 4.0)
    {
        ++data.over4ms;
    }
    if (delayMs > 30.0)
    {
        ++data.over30ms;
    }

    if (!data.hasSeq)
    {
        data.hasSeq = true;
        data.minSeq = seq;
        data.maxSeq = seq;
    }
    else
    {
        if (seq < data.minSeq)
        {
            data.minSeq = seq;
        }
        if (seq > data.maxSeq)
        {
            data.maxSeq = seq;
        }
    }

    if (m_csv.is_open())
    {
        m_csv << flowLabel << "," << seq << "," << std::fixed << std::setprecision(6) << txSec
              << "," << rxSec << "," << std::setprecision(4) << delayMs << "," << header.GetSize()
              << "\n";
    }
}

std::map<std::string, PacketFlowSummary>
PacketLatencyRecorder::ComputeSummaries() const
{
    std::map<std::string, PacketFlowSummary> out;
    for (const auto& [label, data] : m_flows)
    {
        PacketFlowSummary s;
        s.rxPackets = data.delaysMs.size();
        if (s.rxPackets > 0)
        {
            std::vector<double> sorted = data.delaysMs;
            std::sort(sorted.begin(), sorted.end());
            const double sum = std::accumulate(sorted.begin(), sorted.end(), 0.0);
            s.meanDelayMs = sum / static_cast<double>(s.rxPackets);
            s.p95DelayMs = Percentile(sorted, 0.95);
            s.p99DelayMs = Percentile(sorted, 0.99);
            if (data.jitterSamples > 0)
            {
                s.jitterMs = data.jitterSumMs / static_cast<double>(data.jitterSamples);
            }
            s.over4msPct = 100.0 * static_cast<double>(data.over4ms) / static_cast<double>(s.rxPackets);
            s.over30msPct =
                100.0 * static_cast<double>(data.over30ms) / static_cast<double>(s.rxPackets);
            s.expectedPackets = data.hasSeq ? (data.maxSeq - data.minSeq + 1) : s.rxPackets;
            if (s.expectedPackets > s.rxPackets)
            {
                s.lossRatePct = 100.0 *
                                static_cast<double>(s.expectedPackets - s.rxPackets) /
                                static_cast<double>(s.expectedPackets);
            }
        }
        out[label] = s;
    }
    return out;
}

std::map<std::string, PacketFlowSummary>
PacketLatencyRecorder::ComputeGroupedSummaries(
    const std::map<std::string, std::vector<std::string>>& groups) const
{
    std::map<std::string, PacketFlowSummary> out;
    for (const auto& [groupName, labels] : groups)
    {
        PacketFlowSummary s;
        std::vector<double> pooled;
        double jitterSum = 0.0;
        uint64_t jitterSamples = 0;
        uint64_t over4 = 0;
        uint64_t over30 = 0;
        uint64_t expectedTotal = 0;

        for (const auto& label : labels)
        {
            auto it = m_flows.find(label);
            if (it == m_flows.end())
            {
                continue;
            }
            const FlowData& d = it->second;
            pooled.insert(pooled.end(), d.delaysMs.begin(), d.delaysMs.end());
            jitterSum += d.jitterSumMs;
            jitterSamples += d.jitterSamples;
            over4 += d.over4ms;
            over30 += d.over30ms;
            expectedTotal += d.hasSeq ? (d.maxSeq - d.minSeq + 1) : d.delaysMs.size();
        }

        s.rxPackets = pooled.size();
        if (s.rxPackets > 0)
        {
            std::sort(pooled.begin(), pooled.end());
            const double sum = std::accumulate(pooled.begin(), pooled.end(), 0.0);
            s.meanDelayMs = sum / static_cast<double>(s.rxPackets);
            s.p95DelayMs = Percentile(pooled, 0.95);
            s.p99DelayMs = Percentile(pooled, 0.99);
            if (jitterSamples > 0)
            {
                s.jitterMs = jitterSum / static_cast<double>(jitterSamples);
            }
            s.over4msPct = 100.0 * static_cast<double>(over4) / static_cast<double>(s.rxPackets);
            s.over30msPct = 100.0 * static_cast<double>(over30) / static_cast<double>(s.rxPackets);
            s.expectedPackets = expectedTotal;
            if (s.expectedPackets > s.rxPackets)
            {
                s.lossRatePct = 100.0 *
                                static_cast<double>(s.expectedPackets - s.rxPackets) /
                                static_cast<double>(s.expectedPackets);
            }
        }
        out[groupName] = s;
    }
    return out;
}

void
PacketLatencyRecorder::Flush()
{
    if (m_csv.is_open())
    {
        m_csv.flush();
    }
}

} // namespace sweetspot
