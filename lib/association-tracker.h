/*
 * Which STA is associated to which AP, and the handoff support of v199.
 *
 * Replaces v199's global AP_record / STA_record vectors. APs and STAs are
 * referred to by their index in the order they were added (for APs this is
 * also the AP id written to the output files).
 */

#ifndef SWEETSPOT_ASSOCIATION_TRACKER_H
#define SWEETSPOT_ASSOCIATION_TRACKER_H

#include "ns3/mac48-address.h"
#include "ns3/net-device.h"
#include "ns3/node.h"
#include "ns3/ptr.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace sweetspot
{

/// Application run by a STA (values as in v199's typeofapplication).
enum class AppType : uint8_t
{
    NONE = 0,
    VOIP_UPLOAD = 1,
    VOIP_DOWNLOAD = 2,
    TCP_UPLOAD = 3,
    TCP_DOWNLOAD = 4,
};

/**
 * @param app application type
 * @return true for VoIP applications
 */
bool IsVoip(AppType app);

/**
 * Build the value of the WifiPhy "ChannelSettings" attribute.
 * Channels 1-14 are 2.4 GHz (always 20 MHz); the rest are 5 GHz.
 *
 * @param channel channel number
 * @param width width of 5 GHz channels [MHz]
 * @return e.g. "{36, 20, BAND_5GHZ, 0}"
 */
std::string ChannelSettingsStr(uint16_t channel, uint16_t width);

/// An AP.
struct ApInfo
{
    ns3::Ptr<ns3::Node> node;  ///< AP node
    ns3::Mac48Address mac;     ///< MAC address of its Wi-Fi device (the BSSID)
    uint16_t channel = 0;      ///< Wi-Fi channel number
    uint32_t maxAmpduSize = 0; ///< current maximum A-MPDU size [bytes]
    bool controlled = true;    ///< false for external/neighbor APs not managed by the controller
};

/// A STA.
struct StaInfo
{
    ns3::Ptr<ns3::Node> node;            ///< STA node
    ns3::Ptr<ns3::NetDevice> wifiDevice; ///< its Wi-Fi device
    AppType app = AppType::NONE;         ///< primary application (legacy single-app compatibility)
    bool hasVoip = false;                ///< true if this STA carries VoIP / latency-monitored flows
    bool hasBulk = false;                ///< true if this STA carries AC_BE / controllable traffic
    uint32_t maxAmpduSize = 0;           ///< current maximum A-MPDU size [bytes]
    int32_t apIndex = -1;                ///< index of the AP it is associated to; -1 if none
};

/**
 * Keeps the association state of every STA up to date from the StaWifiMac
 * Assoc / DeAssoc traces.
 *
 * Handoff (v199, HANDOFFMETHOD 0): a STA only scans its current channel, so
 * when it is de-associated it is moved to the channel of the nearest AP,
 * where it will associate again.
 */
class AssociationTracker
{
  public:
    /// Called after a STA associates (apIndex >= 0) or de-associates (apIndex == -1).
    using AssocChangeCallback = std::function<void(uint32_t staIndex, int32_t apIndex)>;

    /**
     * @param verbose verbose level (> 0 prints association changes)
     */
    explicit AssociationTracker(uint32_t verbose = 0);

    /**
     * Register an AP. Its index is the number of APs added before it.
     *
     * @param node AP node
     * @param wifiDevice its Wi-Fi device
     * @param channel its channel number
     * @param maxAmpduSize its initial maximum A-MPDU size [bytes]
     * @param controlled false if this AP is external (not managed by CentralAggregationManager)
     */
    void AddAp(ns3::Ptr<ns3::Node> node,
               ns3::Ptr<ns3::NetDevice> wifiDevice,
               uint16_t channel,
               uint32_t maxAmpduSize,
               bool controlled = true);

    /**
     * Register a STA and connect its Assoc / DeAssoc traces. Its index is the
     * number of STAs added before it.
     *
     * @param node STA node
     * @param wifiDevice its Wi-Fi device
     * @param app application it runs
     * @param maxAmpduSize its initial maximum A-MPDU size [bytes]
     */
    void AddSta(ns3::Ptr<ns3::Node> node,
                ns3::Ptr<ns3::NetDevice> wifiDevice,
                AppType app,
                uint32_t maxAmpduSize);

    /**
     * Override traffic flags for multi-application STAs (e.g., running both
     * VoIP and bulk TCP simultaneously).
     *
     * @param staIndex STA index
     * @param hasVoip true if this STA carries VoIP flows
     * @param hasBulk true if this STA's A-MPDU should follow its AP
     */
    void SetStaTrafficFlags(uint32_t staIndex, bool hasVoip, bool hasBulk);

    /**
     * Move de-associated STAs to the channel of the nearest AP.
     *
     * @param enable true if several channels are in use
     * @param channelWidth width of 5 GHz channels [MHz]
     */
    void EnableChannelSwitchOnDeassoc(bool enable, uint16_t channelWidth);

    /**
     * @param cb called on every association change
     */
    void SetAssocChangeCallback(AssocChangeCallback cb);

    /**
     * Nearest AP in the plane, as v199's nearestAp(): distances are truncated
     * to whole meters and the first AP wins a tie.
     *
     * @param node a node with a mobility model
     * @return the AP index
     */
    uint32_t GetNearestAp(ns3::Ptr<ns3::Node> node) const;

    /// @return number of APs
    uint32_t GetNAps() const;
    /// @return number of STAs
    uint32_t GetNStas() const;
    /// @param i AP index @return the AP
    ApInfo& GetAp(uint32_t i);
    /// @param i AP index @return the AP
    const ApInfo& GetAp(uint32_t i) const;
    /// @param i STA index @return the STA
    StaInfo& GetSta(uint32_t i);
    /// @param i STA index @return the STA
    const StaInfo& GetSta(uint32_t i) const;

  private:
    /**
     * @param context trace context, "/NodeList/<id>/..."
     * @return the STA index of the node in the context
     */
    uint32_t StaIndexFromContext(const std::string& context) const;

    /**
     * @param mac BSSID
     * @return the AP index, or -1 if no AP has this MAC
     */
    int32_t ApIndexFromMac(ns3::Mac48Address mac) const;

    /**
     * StaWifiMac Assoc trace sink.
     * @param context trace context
     * @param bssid MAC of the AP
     */
    void OnAssoc(std::string context, ns3::Mac48Address bssid);

    /**
     * StaWifiMac DeAssoc trace sink.
     * @param context trace context
     * @param bssid MAC of the AP
     */
    void OnDeAssoc(std::string context, ns3::Mac48Address bssid);

    std::vector<ApInfo> m_aps;          ///< APs
    std::vector<StaInfo> m_stas;        ///< STAs
    bool m_switchChannel = false;       ///< see EnableChannelSwitchOnDeassoc
    uint16_t m_channelWidth = 20;       ///< width of 5 GHz channels [MHz]
    AssocChangeCallback m_assocChange;  ///< association change callback
    uint32_t m_verbose;                 ///< verbose level
};

} // namespace sweetspot

#endif // SWEETSPOT_ASSOCIATION_TRACKER_H
