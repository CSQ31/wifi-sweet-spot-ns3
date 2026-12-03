#include "flow-kpi-monitor.h"

#include "ns3/abort.h"
#include "ns3/simulator.h"

#include <iostream>

using namespace ns3;

namespace sweetspot
{

FlowKpiMonitor::FlowKpiMonitor(uint32_t verbose)
    : m_verbose(verbose)
{
}

void
FlowKpiMonitor::Install(NodeContainer nodes)
{
    m_monitor = m_helper.Install(nodes);
}

void
FlowKpiMonitor::RegisterFlow(uint16_t destinationPort,
                             const std::string& label,
                             uint32_t staIndex,
                             bool isVoip)
{
    NS_ABORT_MSG_IF(m_byPort.count(destinationPort),
                    "[FlowKpiMonitor] port " << destinationPort << " already registered");
    Flow flow;
    flow.port = destinationPort;
    flow.label = label;
    flow.staIndex = staIndex;
    flow.isVoip = isVoip;
    const std::size_t idx = m_flows.size();
    m_byPort[destinationPort] = idx;
    m_bySta[staIndex].push_back(idx);
    m_flows.push_back(flow);
}

void
FlowKpiMonitor::Start(Time firstSample, Time interval, const std::string& kpiFileName, Time firstSave)
{
    NS_ABORT_MSG_IF(!m_monitor, "[FlowKpiMonitor] Install() must be called before Start()");
    m_interval = interval;
    Simulator::Schedule(firstSample, &FlowKpiMonitor::Sample, this);

    if (!kpiFileName.empty())
    {
        m_kpiFile.open(kpiFileName, std::ofstream::out | std::ofstream::trunc);
        m_kpiFile << "timestamp [s]\tflow ID\tapplication\tdestinationPort\tdelay [s]\t"
                  << "jitter [s]\tnumRxPackets\tnumlostPackets\tthroughput [bps]\n";
        Simulator::Schedule(firstSave, &FlowKpiMonitor::Save, this);
    }
}

const IntervalKpi*
FlowKpiMonitor::GetLastKpiOfSta(uint32_t staIndex) const
{
    auto it = m_bySta.find(staIndex);
    if (it == m_bySta.end() || it->second.empty())
    {
        return nullptr;
    }
    return &m_flows[it->second.front()].last;
}

std::vector<const IntervalKpi*>
FlowKpiMonitor::GetLastVoipKpisOfSta(uint32_t staIndex) const
{
    std::vector<const IntervalKpi*> result;
    auto it = m_bySta.find(staIndex);
    if (it == m_bySta.end())
    {
        return result;
    }
    for (std::size_t idx : it->second)
    {
        if (m_flows[idx].isVoip)
        {
            result.push_back(&m_flows[idx].last);
        }
    }
    return result;
}

Ptr<FlowMonitor>
FlowKpiMonitor::GetMonitor() const
{
    return m_monitor;
}

Ptr<Ipv4FlowClassifier>
FlowKpiMonitor::GetClassifier()
{
    return DynamicCast<Ipv4FlowClassifier>(m_helper.GetClassifier());
}

void
FlowKpiMonitor::Sample()
{
    m_monitor->CheckForLostPackets();
    Ptr<Ipv4FlowClassifier> classifier = GetClassifier();

    for (const auto& [flowId, st] : m_monitor->GetFlowStats())
    {
        Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow(flowId);
        auto it = m_byPort.find(t.destinationPort);
        if (it == m_byPort.end())
        {
            continue;
        }
        Flow& flow = m_flows[it->second];

        IntervalKpi& kpi = flow.last;
        kpi.rxPackets = st.rxPackets - flow.acumRxPackets;
        kpi.lostPackets = st.lostPackets - flow.acumLostPackets;
        kpi.rxBytes = st.rxBytes - flow.acumRxBytes;
        // 0/0 = NaN when no packet arrived in the interval, as in v199
        kpi.delay = (st.delaySum.GetSeconds() - flow.acumDelay) / kpi.rxPackets;
        kpi.jitter = (st.jitterSum.GetSeconds() - flow.acumJitter) / kpi.rxPackets;

        flow.acumDelay = st.delaySum.GetSeconds();
        flow.acumJitter = st.jitterSum.GetSeconds();
        flow.acumRxPackets = st.rxPackets;
        flow.acumLostPackets = st.lostPackets;
        flow.acumRxBytes = st.rxBytes;

        if (m_verbose > 1)
        {
            std::cout << Simulator::Now().GetSeconds() << "\t[FlowKpiMonitor] flow " << flowId
                      << "\t" << flow.label << "\tdelay " << kpi.delay << " s\tjitter "
                      << kpi.jitter << " s\trx " << kpi.rxPackets << "\tlost " << kpi.lostPackets
                      << "\tthroughput " << kpi.rxBytes * 8.0 / m_interval.GetSeconds()
                      << " bps" << std::endl;
        }
    }

    Simulator::Schedule(m_interval, &FlowKpiMonitor::Sample, this);
}

void
FlowKpiMonitor::Save()
{
    for (std::size_t i = 0; i < m_flows.size(); ++i)
    {
        const Flow& flow = m_flows[i];
        m_kpiFile << Simulator::Now().GetSeconds() << "\t" << i << "\t" << flow.label << "\t"
                  << flow.port << "\t" << flow.last.delay << "\t" << flow.last.jitter << "\t"
                  << flow.last.rxPackets << "\t" << flow.last.lostPackets << "\t"
                  << flow.last.rxBytes * 8.0 / m_interval.GetSeconds() << "\n";
    }
    m_kpiFile.flush();

    Simulator::Schedule(m_interval, &FlowKpiMonitor::Save, this);
}

} // namespace sweetspot
