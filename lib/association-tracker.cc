#include "association-tracker.h"

#include "ns3/abort.h"
#include "ns3/callback.h"
#include "ns3/config.h"
#include "ns3/mobility-model.h"
#include "ns3/simulator.h"
#include "ns3/string.h"
#include "ns3/wifi-net-device.h"
#include "ns3/wifi-phy.h"

#include <cmath>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>

using namespace ns3;

namespace sweetspot
{

bool
IsVoip(AppType app)
{
    return app == AppType::VOIP_UPLOAD || app == AppType::VOIP_DOWNLOAD;
}

std::string
ChannelSettingsStr(uint16_t channel, uint16_t width)
{
    std::ostringstream oss;
    if (channel <= 14)
    {
        oss << "{" << channel << ", 20, BAND_2_4GHZ, 0}";
    }
    else
    {
        oss << "{" << channel << ", " << width << ", BAND_5GHZ, 0}";
    }
    return oss.str();
}

AssociationTracker::AssociationTracker(uint32_t verbose)
    : m_verbose(verbose)
{
}

void
AssociationTracker::AddAp(Ptr<Node> node,
                          Ptr<NetDevice> wifiDevice,
                          uint16_t channel,
                          uint32_t maxAmpduSize,
                          bool controlled)
{
    ApInfo ap;
    ap.node = node;
    ap.mac = Mac48Address::ConvertFrom(wifiDevice->GetAddress());
    ap.channel = channel;
    ap.maxAmpduSize = maxAmpduSize;
    ap.controlled = controlled;
    m_aps.push_back(ap);
}

void
AssociationTracker::AddSta(Ptr<Node> node,
                           Ptr<NetDevice> wifiDevice,
                           AppType app,
                           uint32_t maxAmpduSize)
{
    StaInfo sta;
    sta.node = node;
    sta.wifiDevice = wifiDevice;
    sta.app = app;
    sta.hasVoip = IsVoip(app);
    sta.hasBulk = !IsVoip(app);
    sta.maxAmpduSize = maxAmpduSize;
    m_stas.push_back(sta);

    std::ostringstream path;
    path << "/NodeList/" << node->GetId()
         << "/DeviceList/*/$ns3::WifiNetDevice/Mac/$ns3::StaWifiMac/";
    bool ok = Config::ConnectFailSafe(path.str() + "Assoc",
                                      MakeCallback(&AssociationTracker::OnAssoc, this));
    ok = ok && Config::ConnectFailSafe(path.str() + "DeAssoc",
                                       MakeCallback(&AssociationTracker::OnDeAssoc, this));
    NS_ABORT_MSG_IF(!ok, "[AssociationTracker] cannot connect to " << path.str());
}

void
AssociationTracker::SetStaTrafficFlags(uint32_t staIndex, bool hasVoip, bool hasBulk)
{
    StaInfo& sta = m_stas.at(staIndex);
    sta.hasVoip = hasVoip;
    sta.hasBulk = hasBulk;
}

void
AssociationTracker::EnableChannelSwitchOnDeassoc(bool enable, uint16_t channelWidth)
{
    m_switchChannel = enable;
    m_channelWidth = channelWidth;
}

void
AssociationTracker::SetAssocChangeCallback(AssocChangeCallback cb)
{
    m_assocChange = std::move(cb);
}

uint32_t
AssociationTracker::GetNearestAp(Ptr<Node> node) const
{
    Vector posSta = node->GetObject<MobilityModel>()->GetPosition();
    double minimumDistance = m_aps.size() * 100000.0;
    uint32_t nearest = 0;
    for (uint32_t i = 0; i < m_aps.size(); ++i)
    {
        Vector posAp = m_aps[i].node->GetObject<MobilityModel>()->GetPosition();
        // truncated to an integer as in v199
        uint32_t distance = std::sqrt((posSta.x - posAp.x) * (posSta.x - posAp.x) +
                                      (posSta.y - posAp.y) * (posSta.y - posAp.y));
        if (distance < minimumDistance)
        {
            minimumDistance = distance;
            nearest = i;
        }
    }
    return nearest;
}

uint32_t
AssociationTracker::GetNAps() const
{
    return m_aps.size();
}

uint32_t
AssociationTracker::GetNStas() const
{
    return m_stas.size();
}

ApInfo&
AssociationTracker::GetAp(uint32_t i)
{
    return m_aps.at(i);
}

const ApInfo&
AssociationTracker::GetAp(uint32_t i) const
{
    return m_aps.at(i);
}

StaInfo&
AssociationTracker::GetSta(uint32_t i)
{
    return m_stas.at(i);
}

const StaInfo&
AssociationTracker::GetSta(uint32_t i) const
{
    return m_stas.at(i);
}

uint32_t
AssociationTracker::StaIndexFromContext(const std::string& context) const
{
    // context: "/NodeList/<id>/DeviceList/..."
    const std::string prefix = "/NodeList/";
    std::size_t end = context.find('/', prefix.size());
    uint32_t nodeId = std::stoul(context.substr(prefix.size(), end - prefix.size()));
    for (uint32_t i = 0; i < m_stas.size(); ++i)
    {
        if (m_stas[i].node->GetId() == nodeId)
        {
            return i;
        }
    }
    NS_ABORT_MSG("[AssociationTracker] node " << nodeId << " is not a registered STA");
    return 0;
}

int32_t
AssociationTracker::ApIndexFromMac(Mac48Address mac) const
{
    for (uint32_t i = 0; i < m_aps.size(); ++i)
    {
        if (m_aps[i].mac == mac)
        {
            return i;
        }
    }
    return -1;
}

void
AssociationTracker::OnAssoc(std::string context, Mac48Address bssid)
{
    uint32_t staIndex = StaIndexFromContext(context);
    StaInfo& sta = m_stas[staIndex];
    sta.apIndex = ApIndexFromMac(bssid);

    if (m_verbose > 0)
    {
        std::cout << Simulator::Now().GetSeconds() << "\t[Assoc] STA #" << sta.node->GetId()
                  << " associated to AP #" << sta.apIndex << " (" << bssid << ")" << std::endl;
    }
    if (m_assocChange)
    {
        m_assocChange(staIndex, sta.apIndex);
    }
}

void
AssociationTracker::OnDeAssoc(std::string context, Mac48Address bssid)
{
    uint32_t staIndex = StaIndexFromContext(context);
    StaInfo& sta = m_stas[staIndex];
    int32_t oldAp = ApIndexFromMac(bssid);
    sta.apIndex = -1;

    if (m_verbose > 0)
    {
        std::cout << Simulator::Now().GetSeconds() << "\t[DeAssoc] STA #" << sta.node->GetId()
                  << " de-associated from AP #" << oldAp << " (" << bssid << ")" << std::endl;
    }

    if (m_switchChannel)
    {
        uint32_t nearest = GetNearestAp(sta.node);
        uint16_t channel = m_aps[nearest].channel;
        Ptr<WifiPhy> phy = DynamicCast<WifiNetDevice>(sta.wifiDevice)->GetPhy();
        if (phy->IsStateSwitching())
        {
            if (m_verbose > 1)
            {
                std::cout << Simulator::Now().GetSeconds() << "\t[DeAssoc] STA #"
                          << sta.node->GetId() << " is already switching its channel" << std::endl;
            }
        }
        else
        {
            phy->SetAttribute("ChannelSettings",
                              StringValue(ChannelSettingsStr(channel, m_channelWidth)));
            if (m_verbose > 0)
            {
                std::cout << Simulator::Now().GetSeconds() << "\t[DeAssoc] STA #"
                          << sta.node->GetId() << " moved to channel " << channel
                          << " of the nearest AP #" << nearest << std::endl;
            }
        }
    }

    if (m_assocChange)
    {
        m_assocChange(staIndex, -1);
    }
}

} // namespace sweetspot
