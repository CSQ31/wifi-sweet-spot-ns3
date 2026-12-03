#include "central-aggregation-manager.h"

#include "ns3/simulator.h"

#include <cmath>
#include <iostream>

using namespace ns3;

namespace sweetspot
{

CentralAggregationManager::CentralAggregationManager(AssociationTracker& tracker,
                                                     FlowKpiMonitor& kpis,
                                                     ControllerFactory factory,
                                                     uint32_t verbose)
    : m_tracker(tracker),
      m_kpis(kpis),
      m_verbose(verbose)
{
    for (uint32_t i = 0; i < m_tracker.GetNAps(); ++i)
    {
        m_controllers.push_back(factory());
    }
}

void
CentralAggregationManager::SetControlStas(bool enable)
{
    m_controlStas = enable;
}

void
CentralAggregationManager::SetAcMask(uint8_t acs)
{
    m_acs = acs;
}

void
CentralAggregationManager::Start(Time first, Time interval, const std::string& ampduFileName)
{
    m_interval = interval;
    if (!ampduFileName.empty())
    {
        m_ampduFile.open(ampduFileName, std::ofstream::out | std::ofstream::trunc);
        m_ampduFile << "timestamp\tID\ttype\tassociated to AP\tAMPDU set to [bytes]\n";
    }
    Simulator::Schedule(first, &CentralAggregationManager::Tick, this);
}

AmpduController&
CentralAggregationManager::GetController(uint32_t apIndex)
{
    return *m_controllers.at(apIndex);
}

void
CentralAggregationManager::Tick()
{
    const double now = Simulator::Now().GetSeconds();

    for (uint32_t a = 0; a < m_tracker.GetNAps(); ++a)
    {
        ApInfo& ap = m_tracker.GetAp(a);
        if (!ap.controlled)
        {
            continue;
        }

        ControllerInput input;
        input.now = now;
        for (uint32_t s = 0; s < m_tracker.GetNStas(); ++s)
        {
            const StaInfo& sta = m_tracker.GetSta(s);
            if (sta.apIndex != static_cast<int32_t>(a) || !sta.hasVoip)
            {
                continue;
            }
            for (const IntervalKpi* kpi : m_kpis.GetLastVoipKpisOfSta(s))
            {
                if (kpi == nullptr || std::isnan(kpi->delay))
                {
                    continue;
                }
                input.voipDelays.push_back(kpi->delay);
                if (kpi->delay > input.maxVoipDelay)
                {
                    input.maxVoipDelay = kpi->delay;
                }
            }
        }

        const uint32_t current = ap.maxAmpduSize;
        const uint32_t next = m_controllers[a]->Update(current, input);

        if (m_ampduFile.is_open())
        {
            m_ampduFile << now << "\t" << a << "\tAP\t-\t" << next << "\n";
        }
        if (m_verbose > 0)
        {
            std::cout << now << "\t[CentralAggregationManager] AP #" << a
                      << "\thighest VoIP latency " << input.maxVoipDelay << " s\tA-MPDU "
                      << current << " -> " << next << std::endl;
        }
        if (next == current)
        {
            continue;
        }

        SetMaxAmpduSize(ap.node->GetId(), next, m_acs);
        ap.maxAmpduSize = next;

        if (!m_controlStas)
        {
            continue;
        }
        // Pure VoIP STAs never aggregate; STAs with bulk/controllable traffic follow their AP
        for (uint32_t s = 0; s < m_tracker.GetNStas(); ++s)
        {
            StaInfo& sta = m_tracker.GetSta(s);
            if (sta.apIndex != static_cast<int32_t>(a) || !sta.hasBulk)
            {
                continue;
            }
            SetMaxAmpduSize(sta.node->GetId(), next, m_acs);
            sta.maxAmpduSize = next;
            if (m_ampduFile.is_open())
            {
                m_ampduFile << now << "\t" << sta.node->GetId() << "\tSTA \t" << a << "\t" << next
                            << "\n";
            }
        }
    }
    if (m_ampduFile.is_open())
    {
        m_ampduFile.flush();
    }

    Simulator::Schedule(m_interval, &CentralAggregationManager::Tick, this);
}

} // namespace sweetspot
