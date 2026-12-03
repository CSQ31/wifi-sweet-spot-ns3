/*
 * Realistic life-like Wi-Fi scenarios for evaluating dynamic A-MPDU frame
 * aggregation algorithms (Phase 2 of docs/experiment_design.md).
 *
 * Scenarios:
 *   s1   Home/dorm living room: 1 AP, heterogeneous mixed traffic (bidirectional
 *        TCP, bidirectional AC_VO VoIP, bursty 4K chunk TCP, AC_BE gaming UDP)
 *   s2a  Single-device multitasking WITH QoS (AC_VO VoIP + AC_BE TCP, FQ-CoDel)
 *   s2b  Single-device multitasking WITHOUT QoS (AC_BE UDP + AC_BE TCP, FIFO)
 *   s3   Office/corridor roaming: 2 APs (different channels), 120 s, 2.0 m/s
 *        roaming VoIP STA triggering multiple handoffs + target-AP Reset() ablation
 *   s4   Apartment neighbor OBSS interference: 2 APs sharing Ch 36 (different SSIDs),
 *        AP #1 controlled (s1 traffic), AP #2 uncontrolled neighbor (max A-MPDU TCP)
 */

#include "../lib/ampdu-actuator.h"
#include "../lib/ampdu-controller.h"
#include "../lib/association-tracker.h"
#include "../lib/central-aggregation-manager.h"
#include "../lib/flow-kpi-monitor.h"
#include "../lib/packet-latency-recorder.h"

#include "ns3/applications-module.h"
#include "ns3/bridge-module.h"
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/propagation-module.h"
#include "ns3/spectrum-module.h"
#include "ns3/traffic-control-module.h"
#include "ns3/wifi-module.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace ns3;
using namespace sweetspot;

namespace
{

constexpr uint8_t TOS_BE = 0x00;
constexpr uint8_t TOS_VO = 0xc0; // DSCP CS6 -> UP 6 -> AC_VO

struct ChunkRecord
{
    uint32_t id = 0;
    double startSec = 0.0;
    double finishSec = 0.0;
    double durationSec = 0.0;
    bool onTime = false;
};

/**
 * Lightweight sequential TCP chunk sender (simulates 4K DASH/HLS streaming).
 * Sends fixed-size chunks on a persistent TCP connection every `interval` s.
 * If a chunk takes longer than `interval` s to arrive at the receiver's
 * PacketSink, the next chunk starts immediately after completion (no overlap).
 */
class SequentialChunkApp : public SimpleRefCount<SequentialChunkApp>
{
  public:
    SequentialChunkApp(Ptr<Node> senderNode,
                       InetSocketAddress remoteAddr,
                       Ptr<PacketSink> receiverSink,
                       uint64_t chunkBytes,
                       double intervalSec,
                       double startSec,
                       double stopSec,
                       double warmupSec)
        : m_senderNode(senderNode),
          m_remoteAddr(remoteAddr),
          m_sink(receiverSink),
          m_chunkBytes(chunkBytes),
          m_intervalSec(intervalSec),
          m_startSec(startSec),
          m_stopSec(stopSec),
          m_warmupSec(warmupSec)
    {
    }

    void Start()
    {
        m_sink->TraceConnectWithoutContext("Rx", MakeCallback(&SequentialChunkApp::OnSinkRx, this));
        Simulator::Schedule(Seconds(m_startSec), &SequentialChunkApp::ConnectAndBegin, this);
    }

    const std::vector<ChunkRecord>& GetRecords() const
    {
        return m_records;
    }

    /**
     * Account for any chunk still in flight at simulation end so slow
     * algorithms are not unfairly rewarded by dropping tail timeouts.
     */
    void Finalize(double endSec)
    {
        if (m_inFlight && m_currentStartSec >= m_warmupSec)
        {
            ChunkRecord rec;
            rec.id = m_currentChunkId;
            rec.startSec = m_currentStartSec;
            rec.finishSec = endSec;
            rec.durationSec = endSec - m_currentStartSec;
            rec.onTime = false;
            m_records.push_back(rec);
            m_inFlight = false;
        }
    }

  private:
    void ConnectAndBegin()
    {
        m_socket = Socket::CreateSocket(m_senderNode, TcpSocketFactory::GetTypeId());
        m_socket->SetSendCallback(MakeCallback(&SequentialChunkApp::OnSendAvailable, this));
        m_socket->Connect(m_remoteAddr);
        m_nextScheduledStart = m_startSec;
        StartNextChunk();
    }

    void StartNextChunk()
    {
        const double now = Simulator::Now().GetSeconds();
        if (now >= m_stopSec || !m_socket)
        {
            return;
        }
        m_inFlight = true;
        m_currentChunkId++;
        m_currentStartSec = now;
        m_bytesRemainingToSend = m_chunkBytes;
        m_targetSinkBytes = m_sink->GetTotalRx() + m_chunkBytes;
        PumpSend();
    }

    void OnSendAvailable(Ptr<Socket> /*sock*/, uint32_t /*txSpace*/)
    {
        PumpSend();
    }

    void PumpSend()
    {
        if (!m_inFlight || !m_socket || m_bytesRemainingToSend == 0)
        {
            return;
        }
        constexpr uint32_t kWriteSize = 1448;
        while (m_bytesRemainingToSend > 0)
        {
            uint32_t toSend = static_cast<uint32_t>(
                std::min<uint64_t>(kWriteSize, m_bytesRemainingToSend));
            int sent = m_socket->Send(Create<Packet>(toSend));
            if (sent <= 0)
            {
                break;
            }
            m_bytesRemainingToSend -= static_cast<uint64_t>(sent);
        }
    }

    void OnSinkRx(Ptr<const Packet> /*pkt*/, const Address& /*from*/)
    {
        if (!m_inFlight)
        {
            return;
        }
        if (m_sink->GetTotalRx() < m_targetSinkBytes)
        {
            return;
        }
        const double now = Simulator::Now().GetSeconds();
        m_inFlight = false;

        if (m_currentStartSec >= m_warmupSec)
        {
            ChunkRecord rec;
            rec.id = m_currentChunkId;
            rec.startSec = m_currentStartSec;
            rec.finishSec = now;
            rec.durationSec = now - m_currentStartSec;
            rec.onTime = (rec.durationSec <= m_intervalSec);
            m_records.push_back(rec);
        }

        if (now >= m_stopSec)
        {
            return;
        }

        const double nominalNext = m_currentStartSec + m_intervalSec;
        if (now < nominalNext)
        {
            Simulator::Schedule(Seconds(nominalNext - now),
                                &SequentialChunkApp::StartNextChunk,
                                this);
        }
        else
        {
            // Previous chunk exceeded deadline: start next chunk immediately (no overlap)
            Simulator::ScheduleNow(&SequentialChunkApp::StartNextChunk, this);
        }
    }

    Ptr<Node> m_senderNode;
    InetSocketAddress m_remoteAddr;
    Ptr<PacketSink> m_sink;
    Ptr<Socket> m_socket;
    uint64_t m_chunkBytes = 0;
    double m_intervalSec = 2.0;
    double m_startSec = 1.0;
    double m_stopSec = 45.0;
    double m_warmupSec = 5.0;

    bool m_inFlight = false;
    uint32_t m_currentChunkId = 0;
    double m_currentStartSec = 0.0;
    double m_nextScheduledStart = 0.0;
    uint64_t m_bytesRemainingToSend = 0;
    uint64_t m_targetSinkBytes = 0;
    std::vector<ChunkRecord> m_records;
};

struct TcpFlowTrack
{
    std::string label;
    bool isDownload = true;
    Ptr<PacketSink> sink;
    uint64_t bytesAtWarmup = 0;
};

struct HandoffEvent
{
    double timeSec = 0.0;
    uint32_t staIndex = 0;
    int32_t oldAp = -1;
    int32_t newAp = -1;
};

struct AmpduSummary
{
    uint64_t samples = 0;
    double meanBytes = 0.0;
    double oscillationBytes = 0.0;
    double minRatioPct = 0.0;
};

AmpduSummary
AnalyzeAmpduFile(const std::string& path,
                 double warmupSec,
                 uint32_t minAmpdu,
                 bool onlyActiveRoamingAp,
                 const std::vector<HandoffEvent>& handoffs)
{
    AmpduSummary s;
    std::ifstream ifs(path);
    if (!ifs.is_open())
    {
        return s;
    }
    std::string line;
    std::getline(ifs, line); // header

    auto activeApAt = [&](double t) -> uint32_t {
        int32_t ap = 0; // roaming STA starts associated to AP #0
        for (const auto& h : handoffs)
        {
            if (h.timeSec <= t)
            {
                ap = h.newAp;
            }
            else
            {
                break;
            }
        }
        return static_cast<uint32_t>(std::max<int32_t>(0, ap));
    };

    std::map<uint32_t, std::vector<uint32_t>> perAp;
    std::vector<uint32_t> activeSeq;
    while (std::getline(ifs, line))
    {
        std::istringstream iss(line);
        double ts = 0.0;
        uint32_t id = 0;
        std::string type;
        std::string assoc;
        uint32_t bytes = 0;
        if (!(iss >> ts >> id >> type >> assoc >> bytes))
        {
            continue;
        }
        if (type != "AP" || ts < warmupSec)
        {
            continue;
        }
        if (onlyActiveRoamingAp)
        {
            if (id == activeApAt(ts))
            {
                activeSeq.push_back(bytes);
            }
        }
        else
        {
            perAp[id].push_back(bytes);
        }
    }

    double sumBytes = 0.0;
    double sumDiff = 0.0;
    uint64_t diffCount = 0;
    uint64_t minCount = 0;

    auto accumulateSeries = [&](const std::vector<uint32_t>& vals) {
        for (std::size_t i = 0; i < vals.size(); ++i)
        {
            sumBytes += static_cast<double>(vals[i]);
            ++s.samples;
            if (vals[i] <= minAmpdu)
            {
                ++minCount;
            }
            if (i > 0)
            {
                sumDiff += std::abs(static_cast<double>(vals[i]) - static_cast<double>(vals[i - 1]));
                ++diffCount;
            }
        }
    };

    if (onlyActiveRoamingAp)
    {
        accumulateSeries(activeSeq);
    }
    else
    {
        for (const auto& [apId, vals] : perAp)
        {
            accumulateSeries(vals);
        }
    }

    if (s.samples > 0)
    {
        s.meanBytes = sumBytes / static_cast<double>(s.samples);
        s.minRatioPct = 100.0 * static_cast<double>(minCount) / static_cast<double>(s.samples);
    }
    if (diffCount > 0)
    {
        s.oscillationBytes = sumDiff / static_cast<double>(diffCount);
    }
    return s;
}

void
InstallBackbone(Ptr<Node> server,
                Ptr<Node> ap,
                const std::string& subnetBase,
                Ipv4Address& serverIpOut,
                Ipv4Address& apIpOut)
{
    PointToPointHelper p2p;
    p2p.SetDeviceAttribute("DataRate", StringValue("1Gbps"));
    p2p.SetChannelAttribute("Delay", StringValue("1ms"));
    NetDeviceContainer devs = p2p.Install(server, ap);

    Ipv4AddressHelper ipv4;
    ipv4.SetBase(subnetBase.c_str(), "255.255.255.0");
    Ipv4InterfaceContainer ifs = ipv4.Assign(devs);
    serverIpOut = ifs.GetAddress(0);
    apIpOut = ifs.GetAddress(1);
}

void
InstallBulkTcp(Ptr<Node> src,
               Ptr<Node> dst,
               Ipv4Address dstIp,
               uint16_t port,
               double startSec,
               double stopSec,
               const std::string& label,
               bool isDownload,
               std::vector<TcpFlowTrack>& tracks)
{
    PacketSinkHelper sinkHelper("ns3::TcpSocketFactory",
                                InetSocketAddress(Ipv4Address::GetAny(), port));
    ApplicationContainer sinkApps = sinkHelper.Install(dst);
    sinkApps.Start(Seconds(0.5));
    sinkApps.Stop(Seconds(stopSec + 1.0));

    BulkSendHelper bulkHelper("ns3::TcpSocketFactory", InetSocketAddress(dstIp, port));
    bulkHelper.SetAttribute("MaxBytes", UintegerValue(0));
    bulkHelper.SetAttribute("Tos", UintegerValue(TOS_BE));
    ApplicationContainer srcApps = bulkHelper.Install(src);
    srcApps.Start(Seconds(startSec));
    srcApps.Stop(Seconds(stopSec));

    TcpFlowTrack track;
    track.label = label;
    track.isDownload = isDownload;
    track.sink = DynamicCast<PacketSink>(sinkApps.Get(0));
    tracks.push_back(track);
}

void
InstallUdpCbr(Ptr<Node> src,
              Ptr<Node> dst,
              Ipv4Address dstIp,
              uint16_t port,
              uint32_t packetSize,
              const std::string& dataRate,
              uint8_t tos,
              double startSec,
              double stopSec,
              const std::string& label,
              PacketLatencyRecorder& recorder)
{
    PacketSinkHelper sinkHelper("ns3::UdpSocketFactory",
                                InetSocketAddress(Ipv4Address::GetAny(), port));
    sinkHelper.SetAttribute("EnableSeqTsSizeHeader", BooleanValue(true));
    ApplicationContainer sinkApps = sinkHelper.Install(dst);
    sinkApps.Start(Seconds(0.5));
    sinkApps.Stop(Seconds(stopSec + 1.0));
    recorder.AttachToSink(sinkApps.Get(0), label);

    OnOffHelper onoff("ns3::UdpSocketFactory", InetSocketAddress(dstIp, port));
    onoff.SetAttribute("PacketSize", UintegerValue(packetSize));
    onoff.SetAttribute("DataRate", DataRateValue(DataRate(dataRate)));
    onoff.SetAttribute("OnTime", StringValue("ns3::ConstantRandomVariable[Constant=1000]"));
    onoff.SetAttribute("OffTime", StringValue("ns3::ConstantRandomVariable[Constant=0]"));
    onoff.SetAttribute("Tos", UintegerValue(tos));
    onoff.SetAttribute("EnableSeqTsSizeHeader", BooleanValue(true));
    ApplicationContainer srcApps = onoff.Install(src);
    srcApps.Start(Seconds(startSec));
    srcApps.Stop(Seconds(stopSec));
}

void
SetConstantPosition(Ptr<Node> node, Vector pos)
{
    MobilityHelper mobility;
    Ptr<ListPositionAllocator> alloc = CreateObject<ListPositionAllocator>();
    alloc->Add(pos);
    mobility.SetPositionAllocator(alloc);
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(node);
}

void
ScheduleBackAndForth(Ptr<ConstantVelocityMobilityModel> mob,
                     double xMin,
                     double xMax,
                     double speed,
                     double startSec,
                     double stopSec)
{
    const double legSec = (xMax - xMin) / speed;
    bool forward = true;
    for (double t = startSec; t < stopSec; t += legSec)
    {
        double vx = forward ? speed : -speed;
        Simulator::Schedule(Seconds(t),
                            &ConstantVelocityMobilityModel::SetVelocity,
                            mob,
                            Vector(vx, 0.0, 0.0));
        forward = !forward;
    }
    Simulator::Schedule(Seconds(stopSec),
                        &ConstantVelocityMobilityModel::SetVelocity,
                        mob,
                        Vector(0.0, 0.0, 0.0));
}

} // namespace

int
main(int argc, char* argv[])
{
    std::string scenario = "s1";
    std::string algo = "m1";
    bool controlStas = true;
    bool resetOnHandoff = true;
    double simTime = 0.0; // 0 => scenario default (120 s for s3, 45 s otherwise)
    double warmup = 5.0;
    double txPower = -999.0; // sentinel => scenario default (16 dBm; s3 calibrated -2 dBm)
    double latencyBudget = 0.004;
    double controlInterval = 0.25;
    double m2Increase = 1.618;
    double m2Decrease = 0.618;
    uint32_t stepAdjust = 3000;
    uint32_t extraBgStas = 0;
    std::string outputPrefix = "realistic_run";
    std::string gitCommit = "unknown";
    uint32_t verbose = 0;

    CommandLine cmd(__FILE__);
    cmd.AddValue("scenario", "Scenario: s1, s2a, s2b, s3, s4", scenario);
    cmd.AddValue("algo", "Algorithm: noagg, always, m1, m2 (or registered custom)", algo);
    cmd.AddValue("controlStas", "Apply AP A-MPDU limit to associated non-VoIP STAs", controlStas);
    cmd.AddValue("resetOnHandoff", "Call target AP controller Reset() on handoff (s3)", resetOnHandoff);
    cmd.AddValue("simTime", "Simulation time [s] (0 = default: 120 for s3, 45 otherwise)", simTime);
    cmd.AddValue("warmup", "Warmup duration excluded from statistics [s]", warmup);
    cmd.AddValue("txPower", "Wi-Fi TX power [dBm] (-999 = default: 16 dBm, s3: 8 dBm)", txPower);
    cmd.AddValue("latencyBudget", "Controller VoIP latency budget [s]", latencyBudget);
    cmd.AddValue("controlInterval", "Controller/KPI sampling interval [s]", controlInterval);
    cmd.AddValue("m2Increase", "Method #2 increase factor (default 1.618 as test521)", m2Increase);
    cmd.AddValue("m2Decrease", "Method #2 decrease factor (default 0.618 as test521)", m2Decrease);
    cmd.AddValue("stepAdjust", "Method #1 linear step [bytes]", stepAdjust);
    cmd.AddValue("extraBgStas", "Additional background TCP download STAs (for pilot load tuning)", extraBgStas);
    cmd.AddValue("outputPrefix", "Prefix path for output files (_summary.json, _packets.csv, ...)", outputPrefix);
    cmd.AddValue("gitCommit", "Git commit hash recorded into _summary.json for reproducibility", gitCommit);
    cmd.AddValue("verbose", "Verbosity level (0, 1, 2)", verbose);
    cmd.Parse(argc, argv);

    if (scenario != "s1" && scenario != "s2a" && scenario != "s2b" && scenario != "s3" &&
        scenario != "s4")
    {
        NS_FATAL_ERROR("Unknown scenario '" << scenario << "'. Expected s1, s2a, s2b, s3, or s4.");
    }

    if (simTime <= 0.0)
    {
        simTime = (scenario == "s3") ? 120.0 : 45.0;
    }
    if (txPower < -100.0)
    {
        // s3 uses calibrated TxPower (8 dBm w/ RxSensitivity -82 dBm, LogDistance gamma=3)
        // so de-association occurs just past midpoint (~27 m) between APs 50 m apart.
        txPower = (scenario == "s3") ? 8.0 : 16.0;
    }
    NS_ABORT_MSG_IF(simTime <= warmup + 1.0, "simTime must be > warmup + 1.0");

    // Control variables fixed across all scenarios (docs/experiment_design.md Section 3)
    Config::SetDefault("ns3::TcpL4Protocol::SocketType", TypeIdValue(TcpCubic::GetTypeId()));
    Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(1448));
    Config::SetDefault("ns3::WifiMacQueue::MaxSize", QueueSizeValue(QueueSize("500p")));
    Config::SetDefault("ns3::WifiMacQueue::MaxDelay", TimeValue(MilliSeconds(500)));

    ControllerParams ctrlParams;
    ctrlParams.latencyBudget = latencyBudget;
    ctrlParams.minAmpdu = 1600;
    ctrlParams.maxAmpdu = 65535;
    ctrlParams.step = stepAdjust;
    ctrlParams.aggressiveness = 10;
    ctrlParams.m2Increase = m2Increase;
    ctrlParams.m2Decrease = m2Decrease;

    auto makeController = [&]() {
        auto c = CreateController(algo, ctrlParams);
        NS_ABORT_MSG_IF(!c, "Unknown algorithm: " << algo);
        return c;
    };
    const uint32_t initialAmpdu = makeController()->GetInitialSize();
    const bool isDynamic = makeController()->IsDynamic();

    // Shared SpectrumChannel (LogDistance gamma=3.0 + ConstantSpeedDelay)
    Ptr<MultiModelSpectrumChannel> spectrumChannel = CreateObject<MultiModelSpectrumChannel>();
    Ptr<LogDistancePropagationLossModel> lossModel = CreateObject<LogDistancePropagationLossModel>();
    lossModel->SetAttribute("Exponent", DoubleValue(3.0));
    spectrumChannel->AddPropagationLossModel(lossModel);
    spectrumChannel->SetPropagationDelayModel(CreateObject<ConstantSpeedPropagationDelayModel>());

    SpectrumWifiPhyHelper spectrumPhy;
    spectrumPhy.SetChannel(spectrumChannel);
    spectrumPhy.SetErrorRateModel("ns3::NistErrorRateModel");
    spectrumPhy.Set("TxPowerStart", DoubleValue(txPower));
    spectrumPhy.Set("TxPowerEnd", DoubleValue(txPower));
    spectrumPhy.Set("Antennas", UintegerValue(1));
    spectrumPhy.Set("MaxSupportedTxSpatialStreams", UintegerValue(1));
    spectrumPhy.Set("MaxSupportedRxSpatialStreams", UintegerValue(1));
    if (scenario == "s3")
    {
        // Calibrated for reliable de-association near midpoint (25 m) between APs 50 m apart
        spectrumPhy.Set("RxSensitivity", DoubleValue(-82.0));
    }

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ac);
    wifi.SetRemoteStationManager("ns3::IdealWifiManager");

    // Nodes
    NodeContainer serverNodes;
    serverNodes.Create(1);
    Ptr<Node> server = serverNodes.Get(0);
    SetConstantPosition(server, Vector(-5.0, -5.0, 0.0));

    InternetStackHelper internet;
    internet.Install(serverNodes);

    AssociationTracker tracker(verbose);
    FlowKpiMonitor kpiMonitor(verbose);
    PacketLatencyRecorder packetRecorder(outputPrefix + "_packets.csv", warmup);
    std::vector<TcpFlowTrack> tcpTracks;
    std::vector<TcpFlowTrack> neighborTcpTracks;
    std::vector<Ptr<SequentialChunkApp>> chunkApps;
    std::vector<HandoffEvent> handoffs;
    std::map<uint32_t, int32_t> lastAssocAp;

    // Random 0-20 ms start offset for CBR flows so packets don't artificially synchronize
    Ptr<UniformRandomVariable> startJitter = CreateObject<UniformRandomVariable>();
    startJitter->SetAttribute("Min", DoubleValue(0.0));
    startJitter->SetAttribute("Max", DoubleValue(0.020));
    auto jitteredStart = [&]() { return 1.0 + startJitter->GetValue(); };

    NodeContainer allWifiNodes;
    NetDeviceContainer allWifiDevices;
    std::vector<NetDeviceContainer> fifoWifiDevs;

    uint16_t nextPort = 5000;
    auto allocPort = [&]() { return nextPort++; };

    // Helper to build a BSS (1 AP + N STAs) on a given channel, SSID, and IP subnet
    struct BssSetup
    {
        Ptr<Node> apNode;
        NetDeviceContainer apDev;
        NodeContainer staNodes;
        NetDeviceContainer staDevs;
        Ipv4Address serverIp;
        Ipv4Address apWifiIp;
        std::vector<Ipv4Address> staIps;
    };

    auto createBss = [&](const std::string& ssidStr,
                         uint16_t channel,
                         Vector apPos,
                         const std::vector<Vector>& staPositions,
                         const std::string& p2pSubnet,
                         const std::string& wifiSubnet,
                         bool controlledAp,
                         uint32_t apInitialAmpdu) -> BssSetup {
        BssSetup bss;
        NodeContainer apContainer;
        apContainer.Create(1);
        bss.apNode = apContainer.Get(0);
        SetConstantPosition(bss.apNode, apPos);

        bss.staNodes.Create(staPositions.size());
        for (std::size_t i = 0; i < staPositions.size(); ++i)
        {
            SetConstantPosition(bss.staNodes.Get(i), staPositions[i]);
        }

        spectrumPhy.Set("ChannelSettings", StringValue(ChannelSettingsStr(channel, 20)));

        WifiMacHelper mac;
        Ssid ssid(ssidStr);
        mac.SetType("ns3::ApWifiMac",
                    "Ssid", SsidValue(ssid),
                    "QosSupported", BooleanValue(true),
                    "BE_MaxAmpduSize", UintegerValue(apInitialAmpdu),
                    "BK_MaxAmpduSize", UintegerValue(apInitialAmpdu));
        bss.apDev = wifi.Install(spectrumPhy, mac, apContainer);

        mac.SetType("ns3::StaWifiMac",
                    "Ssid", SsidValue(ssid),
                    "ActiveProbing", BooleanValue(true),
                    "QosSupported", BooleanValue(true),
                    "BE_MaxAmpduSize", UintegerValue(apInitialAmpdu),
                    "BK_MaxAmpduSize", UintegerValue(apInitialAmpdu));
        bss.staDevs = wifi.Install(spectrumPhy, mac, bss.staNodes);

        internet.Install(apContainer);
        internet.Install(bss.staNodes);

        if (scenario == "s2a" || scenario == "s2b")
        {
            fifoWifiDevs.push_back(bss.apDev);
            fifoWifiDevs.push_back(bss.staDevs);
        }

        Ipv4Address apP2pIp;
        InstallBackbone(server, bss.apNode, p2pSubnet, bss.serverIp, apP2pIp);

        Ipv4AddressHelper wifiIpv4;
        wifiIpv4.SetBase(wifiSubnet.c_str(), "255.255.255.0");
        Ipv4InterfaceContainer apIf = wifiIpv4.Assign(bss.apDev);
        Ipv4InterfaceContainer staIfs = wifiIpv4.Assign(bss.staDevs);
        bss.apWifiIp = apIf.GetAddress(0);
        for (uint32_t i = 0; i < staIfs.GetN(); ++i)
        {
            bss.staIps.push_back(staIfs.GetAddress(i));
        }

        // Static routes avoid GlobalRouter's shared-SpectrumChannel subnet conflict
        Ipv4StaticRoutingHelper staticRouting;
        Ptr<Ipv4> serverIpv4 = server->GetObject<Ipv4>();
        uint32_t serverP2pIf = serverIpv4->GetInterfaceForAddress(bss.serverIp);
        staticRouting.GetStaticRouting(serverIpv4)
            ->AddNetworkRouteTo(Ipv4Address(wifiSubnet.c_str()),
                                Ipv4Mask("255.255.255.0"),
                                apP2pIp,
                                serverP2pIf);

        Ptr<Ipv4> apIpv4 = bss.apNode->GetObject<Ipv4>();
        uint32_t apP2pIf = apIpv4->GetInterfaceForAddress(apP2pIp);
        staticRouting.GetStaticRouting(apIpv4)->SetDefaultRoute(bss.serverIp, apP2pIf);

        for (uint32_t i = 0; i < bss.staNodes.GetN(); ++i)
        {
            Ptr<Ipv4> staIpv4 = bss.staNodes.Get(i)->GetObject<Ipv4>();
            uint32_t staWifiIf = staIpv4->GetInterfaceForAddress(bss.staIps[i]);
            staticRouting.GetStaticRouting(staIpv4)->SetDefaultRoute(bss.apWifiIp, staWifiIf);
        }

        if (controlledAp)
        {
            tracker.AddAp(bss.apNode, bss.apDev.Get(0), channel, apInitialAmpdu, true);
        }

        allWifiNodes.Add(apContainer);
        allWifiNodes.Add(bss.staNodes);
        allWifiDevices.Add(bss.apDev);
        allWifiDevices.Add(bss.staDevs);
        return bss;
    };

    // Helper to populate s1-style home living room traffic on a BSS
    auto installLivingRoomTraffic = [&](BssSetup& bss, uint32_t firstStaIndex) {
        // STA 0: Laptop (bidirectional bulk TCP, AC_BE)
        tracker.AddSta(bss.staNodes.Get(0), bss.staDevs.Get(0), AppType::TCP_DOWNLOAD, initialAmpdu);
        tracker.SetStaTrafficFlags(firstStaIndex + 0, false, true);
        uint16_t pTcpDown = allocPort();
        InstallBulkTcp(server, bss.staNodes.Get(0), bss.staIps[0], pTcpDown, 1.0, simTime,
                       "laptop_tcp_down", true, tcpTracks);
        kpiMonitor.RegisterFlow(pTcpDown, "laptop_tcp_down", firstStaIndex + 0, false);

        uint16_t pTcpUp = allocPort();
        InstallBulkTcp(bss.staNodes.Get(0), server, bss.serverIp, pTcpUp, 1.0, simTime,
                       "laptop_tcp_up", false, tcpTracks);
        kpiMonitor.RegisterFlow(pTcpUp, "laptop_tcp_up", firstStaIndex + 0, false);

        // STA 1: Phone (bidirectional VoIP, AC_VO, 160 B / 20 ms = 64 kbps)
        tracker.AddSta(bss.staNodes.Get(1), bss.staDevs.Get(1), AppType::VOIP_UPLOAD, 0);
        tracker.SetStaTrafficFlags(firstStaIndex + 1, true, false);
        uint16_t pVoipUp = allocPort();
        InstallUdpCbr(bss.staNodes.Get(1), server, bss.serverIp, pVoipUp, 160, "64kbps", TOS_VO,
                      jitteredStart(), simTime, "voip_up", packetRecorder);
        kpiMonitor.RegisterFlow(pVoipUp, "voip_up", firstStaIndex + 1, true);

        uint16_t pVoipDown = allocPort();
        InstallUdpCbr(server, bss.staNodes.Get(1), bss.staIps[1], pVoipDown, 160, "64kbps", TOS_VO,
                      jitteredStart(), simTime, "voip_down", packetRecorder);
        kpiMonitor.RegisterFlow(pVoipDown, "voip_down", firstStaIndex + 1, true);

        // STA 2: TV (4K sequential chunk TCP: 4 MB every 2.0 s, AC_BE)
        tracker.AddSta(bss.staNodes.Get(2), bss.staDevs.Get(2), AppType::TCP_DOWNLOAD, initialAmpdu);
        tracker.SetStaTrafficFlags(firstStaIndex + 2, false, true);
        uint16_t pChunk = allocPort();
        PacketSinkHelper chunkSinkHelper("ns3::TcpSocketFactory",
                                         InetSocketAddress(Ipv4Address::GetAny(), pChunk));
        ApplicationContainer chunkSinkApps = chunkSinkHelper.Install(bss.staNodes.Get(2));
        chunkSinkApps.Start(Seconds(0.5));
        chunkSinkApps.Stop(Seconds(simTime + 1.0));
        Ptr<PacketSink> chunkSink = DynamicCast<PacketSink>(chunkSinkApps.Get(0));
        Ptr<SequentialChunkApp> chunkApp = Create<SequentialChunkApp>(
            server,
            InetSocketAddress(bss.staIps[2], pChunk),
            chunkSink,
            4ULL * 1024ULL * 1024ULL,
            2.0,
            1.2,
            simTime,
            warmup);
        chunkApp->Start();
        chunkApps.push_back(chunkApp);
        kpiMonitor.RegisterFlow(pChunk, "tv_4k_chunk", firstStaIndex + 2, false);

        // STA 3: Desktop (bidirectional online gaming UDP, AC_BE, 80 B / 16 ms = 40 kbps)
        tracker.AddSta(bss.staNodes.Get(3), bss.staDevs.Get(3), AppType::TCP_DOWNLOAD, initialAmpdu);
        tracker.SetStaTrafficFlags(firstStaIndex + 3, false, true);
        uint16_t pGameUp = allocPort();
        InstallUdpCbr(bss.staNodes.Get(3), server, bss.serverIp, pGameUp, 80, "40kbps", TOS_BE,
                      jitteredStart(), simTime, "game_up", packetRecorder);
        kpiMonitor.RegisterFlow(pGameUp, "game_up", firstStaIndex + 3, false);

        uint16_t pGameDown = allocPort();
        InstallUdpCbr(server, bss.staNodes.Get(3), bss.staIps[3], pGameDown, 80, "40kbps", TOS_BE,
                      jitteredStart(), simTime, "game_down", packetRecorder);
        kpiMonitor.RegisterFlow(pGameDown, "game_down", firstStaIndex + 3, false);

        // Optional extra background TCP download STAs (for pilot load tuning)
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            uint32_t localIdx = 4 + e;
            tracker.AddSta(bss.staNodes.Get(localIdx),
                           bss.staDevs.Get(localIdx),
                           AppType::TCP_DOWNLOAD,
                           initialAmpdu);
            tracker.SetStaTrafficFlags(firstStaIndex + localIdx, false, true);
            uint16_t pBg = allocPort();
            InstallBulkTcp(server, bss.staNodes.Get(localIdx), bss.staIps[localIdx], pBg, 1.0,
                           simTime, "extra_bg_tcp_" + std::to_string(e), true, tcpTracks);
            kpiMonitor.RegisterFlow(pBg, "extra_bg_tcp_" + std::to_string(e),
                                    firstStaIndex + localIdx, false);
        }
    };

    // ==================== Build chosen scenario ====================
    if (scenario == "s1")
    {
        std::vector<Vector> stas = {
            Vector(6.0, 0.0, 1.0),
            Vector(-7.0, 3.0, 1.0),
            Vector(4.0, -8.0, 1.0),
            Vector(-5.0, -6.0, 1.0),
        };
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            stas.push_back(Vector(8.0 + e, 2.0, 1.0));
        }
        BssSetup bss =
            createBss("home-ap", 36, Vector(0.0, 0.0, 1.5), stas, "10.0.1.0", "10.1.1.0", true,
                      initialAmpdu);
        installLivingRoomTraffic(bss, 0);
    }
    else if (scenario == "s2a" || scenario == "s2b")
    {
        std::vector<Vector> stas = {Vector(8.0, 0.0, 1.0), Vector(-8.0, 0.0, 1.0)};
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            stas.push_back(Vector(0.0, 8.0 + e, 1.0));
        }
        BssSetup bss =
            createBss("home-ap", 36, Vector(0.0, 0.0, 1.5), stas, "10.0.1.0", "10.1.1.0", true,
                      initialAmpdu);

        const uint8_t udpTos = (scenario == "s2a") ? TOS_VO : TOS_BE;
        for (uint32_t i = 0; i < 2; ++i)
        {
            tracker.AddSta(bss.staNodes.Get(i), bss.staDevs.Get(i), AppType::TCP_DOWNLOAD,
                           initialAmpdu);
            // Multitasking STA: reports VoIP latency AND its AC_BE A-MPDU follows the AP
            tracker.SetStaTrafficFlags(i, true, true);

            uint16_t pTcp = allocPort();
            InstallBulkTcp(server, bss.staNodes.Get(i), bss.staIps[i], pTcp, 1.0, simTime,
                           "sta" + std::to_string(i) + "_tcp_down", true, tcpTracks);
            kpiMonitor.RegisterFlow(pTcp, "sta" + std::to_string(i) + "_tcp_down", i, false);

            uint16_t pVoipUp = allocPort();
            InstallUdpCbr(bss.staNodes.Get(i), server, bss.serverIp, pVoipUp, 160, "64kbps",
                          udpTos, jitteredStart(), simTime, "sta" + std::to_string(i) + "_voip_up",
                          packetRecorder);
            kpiMonitor.RegisterFlow(pVoipUp, "sta" + std::to_string(i) + "_voip_up", i, true);

            uint16_t pVoipDown = allocPort();
            InstallUdpCbr(server, bss.staNodes.Get(i), bss.staIps[i], pVoipDown, 160, "64kbps",
                          udpTos, jitteredStart(), simTime, "sta" + std::to_string(i) + "_voip_down",
                          packetRecorder);
            kpiMonitor.RegisterFlow(pVoipDown, "sta" + std::to_string(i) + "_voip_down", i, true);
        }
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            uint32_t idx = 2 + e;
            tracker.AddSta(bss.staNodes.Get(idx), bss.staDevs.Get(idx), AppType::TCP_DOWNLOAD,
                           initialAmpdu);
            tracker.SetStaTrafficFlags(idx, false, true);
            uint16_t pBg = allocPort();
            InstallBulkTcp(server, bss.staNodes.Get(idx), bss.staIps[idx], pBg, 1.0, simTime,
                           "extra_bg_tcp_" + std::to_string(e), true, tcpTracks);
            kpiMonitor.RegisterFlow(pBg, "extra_bg_tcp_" + std::to_string(e), idx, false);
        }
    }
    else if (scenario == "s3")
    {
        // 2 APs (Ch 36 at x=0, Ch 40 at x=50) sharing one SSID on a single L2/L3 roaming subnet
        // Note: use separate subnets per AP with global routing + roaming STA on Ch 36 initially
        NodeContainer apNodes;
        apNodes.Create(2);
        SetConstantPosition(apNodes.Get(0), Vector(0.0, 0.0, 2.5));
        SetConstantPosition(apNodes.Get(1), Vector(50.0, 0.0, 2.5));

        NodeContainer staticStasAp0;
        staticStasAp0.Create(2 + extraBgStas);
        SetConstantPosition(staticStasAp0.Get(0), Vector(3.0, 2.0, 1.0));
        SetConstantPosition(staticStasAp0.Get(1), Vector(3.0, -2.0, 1.0));
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            SetConstantPosition(staticStasAp0.Get(2 + e), Vector(4.0, 3.0 + e, 1.0));
        }

        NodeContainer staticStasAp1;
        staticStasAp1.Create(2 + extraBgStas);
        SetConstantPosition(staticStasAp1.Get(0), Vector(47.0, 2.0, 1.0));
        SetConstantPosition(staticStasAp1.Get(1), Vector(47.0, -2.0, 1.0));
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            SetConstantPosition(staticStasAp1.Get(2 + e), Vector(46.0, 3.0 + e, 1.0));
        }

        NodeContainer roamSta;
        roamSta.Create(1);
        MobilityHelper roamMob;
        roamMob.SetMobilityModel("ns3::ConstantVelocityMobilityModel");
        roamMob.Install(roamSta);
        Ptr<ConstantVelocityMobilityModel> roamVel =
            roamSta.Get(0)->GetObject<ConstantVelocityMobilityModel>();
        roamVel->SetPosition(Vector(5.0, 0.0, 1.0));
        ScheduleBackAndForth(roamVel, 5.0, 45.0, 2.0, 5.0, simTime);

        Ssid roamSsid("office-roam");
        WifiMacHelper mac;

        // AP 0 (Ch 36) + its static STAs + roaming STA (starts on Ch 36)
        spectrumPhy.Set("ChannelSettings", StringValue(ChannelSettingsStr(36, 20)));
        mac.SetType("ns3::ApWifiMac",
                    "Ssid", SsidValue(roamSsid),
                    "QosSupported", BooleanValue(true),
                    "BE_MaxAmpduSize", UintegerValue(initialAmpdu),
                    "BK_MaxAmpduSize", UintegerValue(initialAmpdu));
        NetDeviceContainer ap0Dev = wifi.Install(spectrumPhy, mac, apNodes.Get(0));

        mac.SetType("ns3::StaWifiMac",
                    "Ssid", SsidValue(roamSsid),
                    "ActiveProbing", BooleanValue(true),
                    "MaxMissedBeacons", UintegerValue(5),
                    "QosSupported", BooleanValue(true),
                    "BE_MaxAmpduSize", UintegerValue(initialAmpdu),
                    "BK_MaxAmpduSize", UintegerValue(initialAmpdu));
        NetDeviceContainer sta0Devs = wifi.Install(spectrumPhy, mac, staticStasAp0);
        NetDeviceContainer roamDev = wifi.Install(spectrumPhy, mac, roamSta);

        // AP 1 (Ch 40) + its static STAs
        spectrumPhy.Set("ChannelSettings", StringValue(ChannelSettingsStr(40, 20)));
        mac.SetType("ns3::ApWifiMac",
                    "Ssid", SsidValue(roamSsid),
                    "QosSupported", BooleanValue(true),
                    "BE_MaxAmpduSize", UintegerValue(initialAmpdu),
                    "BK_MaxAmpduSize", UintegerValue(initialAmpdu));
        NetDeviceContainer ap1Dev = wifi.Install(spectrumPhy, mac, apNodes.Get(1));

        mac.SetType("ns3::StaWifiMac",
                    "Ssid", SsidValue(roamSsid),
                    "ActiveProbing", BooleanValue(true),
                    "MaxMissedBeacons", UintegerValue(5),
                    "QosSupported", BooleanValue(true),
                    "BE_MaxAmpduSize", UintegerValue(initialAmpdu),
                    "BK_MaxAmpduSize", UintegerValue(initialAmpdu));
        NetDeviceContainer sta1Devs = wifi.Install(spectrumPhy, mac, staticStasAp1);

        // L2 roaming topology (same pattern as sweet-spot-paper.cc):
        // AP0/AP1 --(10Gbps, 6560ns CSMA)-- Hub(Bridge) -- Router --(1Gbps, 1ms P2P)-- Server
        Config::SetDefault("ns3::ArpCache::AliveTimeout", TimeValue(Seconds(1.0)));
        NodeContainer hubNode;
        hubNode.Create(1);
        NodeContainer routerNode;
        routerNode.Create(1);
        SetConstantPosition(hubNode.Get(0), Vector(25.0, -5.0, 0.0));
        SetConstantPosition(routerNode.Get(0), Vector(10.0, -5.0, 0.0));

        CsmaHelper csma;
        csma.SetChannelAttribute("DataRate", StringValue("10Gbps"));
        csma.SetChannelAttribute("Delay", TimeValue(NanoSeconds(6560)));

        NetDeviceContainer linkAp0 = csma.Install(NodeContainer(apNodes.Get(0), hubNode.Get(0)));
        NetDeviceContainer linkAp1 = csma.Install(NodeContainer(apNodes.Get(1), hubNode.Get(0)));
        NetDeviceContainer linkRtr = csma.Install(NodeContainer(routerNode.Get(0), hubNode.Get(0)));

        BridgeHelper bridge;
        bridge.Install(apNodes.Get(0), NetDeviceContainer(ap0Dev.Get(0), linkAp0.Get(0)));
        bridge.Install(apNodes.Get(1), NetDeviceContainer(ap1Dev.Get(0), linkAp1.Get(0)));
        NetDeviceContainer hubDevs;
        hubDevs.Add(linkAp0.Get(1));
        hubDevs.Add(linkAp1.Get(1));
        hubDevs.Add(linkRtr.Get(1));
        bridge.Install(hubNode.Get(0), hubDevs);

        internet.Install(routerNode);
        internet.Install(staticStasAp0);
        internet.Install(staticStasAp1);
        internet.Install(roamSta);

        Ipv4AddressHelper wifiIpv4;
        wifiIpv4.SetBase("10.1.0.0", "255.255.255.0");
        Ipv4Address routerWifiIp = wifiIpv4.Assign(NetDeviceContainer(linkRtr.Get(0))).GetAddress(0);
        Ipv4InterfaceContainer sta0Ifs = wifiIpv4.Assign(sta0Devs);
        Ipv4InterfaceContainer sta1Ifs = wifiIpv4.Assign(sta1Devs);
        Ipv4Address roamIp = wifiIpv4.Assign(roamDev).GetAddress(0);

        Ipv4Address serverIp;
        Ipv4Address routerP2pIp;
        InstallBackbone(server, routerNode.Get(0), "10.0.1.0", serverIp, routerP2pIp);

        // Static routes between 10.0.1.0/24 (Server) and 10.1.0.0/24 (Roaming Wi-Fi subnet)
        Ipv4StaticRoutingHelper staticRouting;
        Ptr<Ipv4> serverIpv4 = server->GetObject<Ipv4>();
        uint32_t serverP2pIf = serverIpv4->GetInterfaceForAddress(serverIp);
        staticRouting.GetStaticRouting(serverIpv4)
            ->AddNetworkRouteTo(Ipv4Address("10.1.0.0"),
                                Ipv4Mask("255.255.255.0"),
                                routerP2pIp,
                                serverP2pIf);
        auto setStaDefault = [&](Ptr<Node> sta, Ipv4Address staIp) {
            Ptr<Ipv4> ipv4Obj = sta->GetObject<Ipv4>();
            uint32_t ifIdx = ipv4Obj->GetInterfaceForAddress(staIp);
            staticRouting.GetStaticRouting(ipv4Obj)->SetDefaultRoute(routerWifiIp, ifIdx);
        };
        for (uint32_t i = 0; i < staticStasAp0.GetN(); ++i)
        {
            setStaDefault(staticStasAp0.Get(i), sta0Ifs.GetAddress(i));
        }
        for (uint32_t i = 0; i < staticStasAp1.GetN(); ++i)
        {
            setStaDefault(staticStasAp1.Get(i), sta1Ifs.GetAddress(i));
        }
        setStaDefault(roamSta.Get(0), roamIp);

        tracker.AddAp(apNodes.Get(0), ap0Dev.Get(0), 36, initialAmpdu, true);
        tracker.AddAp(apNodes.Get(1), ap1Dev.Get(0), 40, initialAmpdu, true);
        tracker.EnableChannelSwitchOnDeassoc(true, 20);

        uint32_t staIdx = 0;
        // AP 0 static background: 1 TCP download + 1 TCP upload (+ optional extra)
        tracker.AddSta(staticStasAp0.Get(0), sta0Devs.Get(0), AppType::TCP_DOWNLOAD, initialAmpdu);
        uint16_t p = allocPort();
        InstallBulkTcp(server, staticStasAp0.Get(0), sta0Ifs.GetAddress(0), p, 1.0, simTime,
                       "ap0_tcp_down", true, tcpTracks);
        kpiMonitor.RegisterFlow(p, "ap0_tcp_down", staIdx++, false);

        tracker.AddSta(staticStasAp0.Get(1), sta0Devs.Get(1), AppType::TCP_UPLOAD, initialAmpdu);
        p = allocPort();
        InstallBulkTcp(staticStasAp0.Get(1), server, serverIp, p, 1.0, simTime,
                       "ap0_tcp_up", false, tcpTracks);
        kpiMonitor.RegisterFlow(p, "ap0_tcp_up", staIdx++, false);

        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            tracker.AddSta(staticStasAp0.Get(2 + e), sta0Devs.Get(2 + e), AppType::TCP_DOWNLOAD,
                           initialAmpdu);
            p = allocPort();
            InstallBulkTcp(server, staticStasAp0.Get(2 + e), sta0Ifs.GetAddress(2 + e), p, 1.0,
                           simTime, "ap0_extra_tcp_" + std::to_string(e), true, tcpTracks);
            kpiMonitor.RegisterFlow(p, "ap0_extra_tcp_" + std::to_string(e), staIdx++, false);
        }

        // AP 1 static background: 1 TCP download + 1 TCP upload (+ optional extra)
        tracker.AddSta(staticStasAp1.Get(0), sta1Devs.Get(0), AppType::TCP_DOWNLOAD, initialAmpdu);
        p = allocPort();
        InstallBulkTcp(server, staticStasAp1.Get(0), sta1Ifs.GetAddress(0), p, 1.0, simTime,
                       "ap1_tcp_down", true, tcpTracks);
        kpiMonitor.RegisterFlow(p, "ap1_tcp_down", staIdx++, false);

        tracker.AddSta(staticStasAp1.Get(1), sta1Devs.Get(1), AppType::TCP_UPLOAD, initialAmpdu);
        p = allocPort();
        InstallBulkTcp(staticStasAp1.Get(1), server, serverIp, p, 1.0, simTime,
                       "ap1_tcp_up", false, tcpTracks);
        kpiMonitor.RegisterFlow(p, "ap1_tcp_up", staIdx++, false);

        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            tracker.AddSta(staticStasAp1.Get(2 + e), sta1Devs.Get(2 + e), AppType::TCP_DOWNLOAD,
                           initialAmpdu);
            p = allocPort();
            InstallBulkTcp(server, staticStasAp1.Get(2 + e), sta1Ifs.GetAddress(2 + e), p, 1.0,
                           simTime, "ap1_extra_tcp_" + std::to_string(e), true, tcpTracks);
            kpiMonitor.RegisterFlow(p, "ap1_extra_tcp_" + std::to_string(e), staIdx++, false);
        }

        // Roaming VoIP phone
        const uint32_t roamStaIdx = staIdx++;
        tracker.AddSta(roamSta.Get(0), roamDev.Get(0), AppType::VOIP_UPLOAD, 0);
        tracker.SetStaTrafficFlags(roamStaIdx, true, false);
        uint16_t pVoipUp = allocPort();
        InstallUdpCbr(roamSta.Get(0), server, serverIp, pVoipUp, 160, "64kbps", TOS_VO,
                      jitteredStart(), simTime, "roam_voip_up", packetRecorder);
        kpiMonitor.RegisterFlow(pVoipUp, "roam_voip_up", roamStaIdx, true);

        uint16_t pVoipDown = allocPort();
        InstallUdpCbr(server, roamSta.Get(0), roamIp, pVoipDown, 160, "64kbps", TOS_VO,
                      jitteredStart(), simTime, "roam_voip_down", packetRecorder);
        kpiMonitor.RegisterFlow(pVoipDown, "roam_voip_down", roamStaIdx, true);

        allWifiNodes.Add(staticStasAp0);
        allWifiNodes.Add(staticStasAp1);
        allWifiNodes.Add(roamSta);
    }
    else if (scenario == "s4")
    {
        // Home BSS (AP #1, Ch 36, controlled)
        std::vector<Vector> homeStas = {
            Vector(6.0, 0.0, 1.0),
            Vector(-7.0, 3.0, 1.0),
            Vector(4.0, -8.0, 1.0),
            Vector(-5.0, -6.0, 1.0),
        };
        for (uint32_t e = 0; e < extraBgStas; ++e)
        {
            homeStas.push_back(Vector(8.0 + e, 2.0, 1.0));
        }
        BssSetup homeBss =
            createBss("home-ap", 36, Vector(0.0, 0.0, 1.5), homeStas, "10.0.1.0", "10.1.1.0", true,
                      initialAmpdu);
        installLivingRoomTraffic(homeBss, 0);

        // Neighbor BSS (AP #2, Ch 36, DIFFERENT SSID, UNCONTROLLED, always max A-MPDU = 65535)
        std::vector<Vector> neighborStas = {Vector(24.0, 3.0, 1.0), Vector(24.0, -3.0, 1.0)};
        BssSetup neighborBss =
            createBss("neighbor-ap", 36, Vector(20.0, 0.0, 1.5), neighborStas, "10.0.2.0",
                      "10.1.2.0", false, 65535);
        for (uint32_t i = 0; i < 2; ++i)
        {
            uint16_t pNbr = allocPort();
            InstallBulkTcp(server, neighborBss.staNodes.Get(i), neighborBss.staIps[i], pNbr, 1.0,
                           simTime, "neighbor_tcp_" + std::to_string(i), true, neighborTcpTracks);
        }
    }

    // Use FifoQueueDisc for BOTH s2a and s2b so they differ strictly in ToS (AC_VO vs AC_BE)
    if (scenario == "s2a" || scenario == "s2b")
    {
        TrafficControlHelper tchUninstall;
        TrafficControlHelper tchFifo;
        tchFifo.SetRootQueueDisc("ns3::FifoQueueDisc", "MaxSize", StringValue("1000p"));
        for (auto& devs : fifoWifiDevs)
        {
            tchUninstall.Uninstall(devs);
            tchFifo.Install(devs);
        }
    }

    // Static routes are configured per BSS; s3 uses a single L2 bridged subnet.

    // FlowMonitor installed on server + all Wi-Fi endpoint nodes
    kpiMonitor.Install(serverNodes);
    kpiMonitor.Install(allWifiNodes);
    kpiMonitor.Start(Seconds(1.0 + controlInterval), Seconds(controlInterval), "", Seconds(0.0));

    // Central A-MPDU Aggregation Manager (only touches AC_BE and AC_BK)
    CentralAggregationManager manager(tracker, kpiMonitor, makeController, verbose);
    manager.SetAcMask(AC_MASK_BE | AC_MASK_BK);
    manager.SetControlStas(controlStas);

    // Track handoffs and optionally reset target AP's controller (s3)
    tracker.SetAssocChangeCallback([&](uint32_t staIndex, int32_t newAp) {
        if (newAp < 0)
        {
            return;
        }
        auto it = lastAssocAp.find(staIndex);
        if (it != lastAssocAp.end() && it->second != newAp)
        {
            const double now = Simulator::Now().GetSeconds();
            if (now >= warmup)
            {
                HandoffEvent ev{now, staIndex, it->second, newAp};
                handoffs.push_back(ev);
            }
            if (resetOnHandoff && tracker.GetSta(staIndex).hasVoip &&
                tracker.GetAp(static_cast<uint32_t>(newAp)).controlled)
            {
                manager.GetController(static_cast<uint32_t>(newAp)).Reset();
            }
        }
        lastAssocAp[staIndex] = newAp;
    });

    const std::string ampduFile = outputPrefix + "_ampdu.txt";
    if (isDynamic)
    {
        manager.Start(Seconds(1.0 + controlInterval), Seconds(controlInterval), ampduFile);
    }

    // Snapshot TCP bytes at warmup boundary so throughput excludes warmup
    Simulator::Schedule(Seconds(warmup), [&]() {
        for (auto& tr : tcpTracks)
        {
            tr.bytesAtWarmup = tr.sink->GetTotalRx();
        }
        for (auto& tr : neighborTcpTracks)
        {
            tr.bytesAtWarmup = tr.sink->GetTotalRx();
        }
    });

    Simulator::Stop(Seconds(simTime + 0.5));
    Simulator::Run();

    // ==================== Collect & write outputs ====================
    packetRecorder.Flush();
    for (auto& app : chunkApps)
    {
        app->Finalize(simTime);
    }

    const double measSec = simTime - warmup;
    double tcpDownMbps = 0.0;
    double tcpUpMbps = 0.0;
    for (const auto& tr : tcpTracks)
    {
        const uint64_t total = tr.sink->GetTotalRx();
        const uint64_t delta = (total >= tr.bytesAtWarmup) ? (total - tr.bytesAtWarmup) : 0;
        const double mbps = (static_cast<double>(delta) * 8.0) / (measSec * 1e6);
        if (tr.isDownload)
        {
            tcpDownMbps += mbps;
        }
        else
        {
            tcpUpMbps += mbps;
        }
    }
    const double tcpTotalMbps = tcpDownMbps + tcpUpMbps;

    double neighborTcpMbps = 0.0;
    for (const auto& tr : neighborTcpTracks)
    {
        const uint64_t total = tr.sink->GetTotalRx();
        const uint64_t delta = (total >= tr.bytesAtWarmup) ? (total - tr.bytesAtWarmup) : 0;
        neighborTcpMbps += (static_cast<double>(delta) * 8.0) / (measSec * 1e6);
    }

    auto pktSummaries = packetRecorder.ComputeSummaries();
    std::map<std::string, std::vector<std::string>> aggGroups;
    for (const auto& [label, _] : pktSummaries)
    {
        if (label.find("voip") != std::string::npos)
        {
            aggGroups["voip_all"].push_back(label);
            if (label.find("_up") != std::string::npos)
            {
                aggGroups["voip_up_all"].push_back(label);
            }
            if (label.find("_down") != std::string::npos)
            {
                aggGroups["voip_down_all"].push_back(label);
            }
        }
        else if (label.find("game") != std::string::npos)
        {
            aggGroups["game_all"].push_back(label);
        }
    }
    auto aggSummaries = packetRecorder.ComputeGroupedSummaries(aggGroups);

    AmpduSummary ampduStats =
        isDynamic ? AnalyzeAmpduFile(ampduFile, warmup, ctrlParams.minAmpdu, (scenario == "s3"),
                                     handoffs)
                  : AmpduSummary{};
    if (!isDynamic)
    {
        ampduStats.meanBytes = static_cast<double>(initialAmpdu);
        ampduStats.minRatioPct = (initialAmpdu <= ctrlParams.minAmpdu) ? 100.0 : 0.0;
    }

    // Write 4K chunks CSV if any
    uint64_t totalChunks = 0;
    uint64_t onTimeChunks = 0;
    double chunkDurSum = 0.0;
    if (!chunkApps.empty())
    {
        std::ofstream cfs(outputPrefix + "_chunks.csv", std::ofstream::out | std::ofstream::trunc);
        cfs << "chunk_id,start_s,finish_s,duration_s,on_time\n";
        for (const auto& app : chunkApps)
        {
            for (const auto& r : app->GetRecords())
            {
                cfs << r.id << "," << std::fixed << std::setprecision(4) << r.startSec << ","
                    << r.finishSec << "," << r.durationSec << "," << (r.onTime ? 1 : 0) << "\n";
                ++totalChunks;
                if (r.onTime)
                {
                    ++onTimeChunks;
                }
                chunkDurSum += r.durationSec;
            }
        }
    }

    // Write handoffs CSV if s3
    if (scenario == "s3")
    {
        std::ofstream hfs(outputPrefix + "_handoffs.csv", std::ofstream::out | std::ofstream::trunc);
        hfs << "time_s,sta_index,old_ap,new_ap\n";
        for (const auto& h : handoffs)
        {
            hfs << std::fixed << std::setprecision(4) << h.timeSec << "," << h.staIndex << ","
                << h.oldAp << "," << h.newAp << "\n";
        }
    }

    // Write structured JSON summary (one file per run, never appended)
    auto writeFlowJson = [](std::ofstream& os, const PacketFlowSummary& s) {
        os << "      \"rx_packets\": " << s.rxPackets << ",\n";
        os << "      \"expected_packets\": " << s.expectedPackets << ",\n";
        os << "      \"loss_rate_pct\": " << s.lossRatePct << ",\n";
        os << "      \"mean_delay_ms\": " << s.meanDelayMs << ",\n";
        os << "      \"p95_delay_ms\": " << s.p95DelayMs << ",\n";
        os << "      \"p99_delay_ms\": " << s.p99DelayMs << ",\n";
        os << "      \"jitter_ms\": " << s.jitterMs << ",\n";
        os << "      \"over_4ms_pct\": " << s.over4msPct << ",\n";
        os << "      \"over_30ms_pct\": " << s.over30msPct << "\n";
    };

    std::ofstream jfs(outputPrefix + "_summary.json", std::ofstream::out | std::ofstream::trunc);
    NS_ABORT_MSG_IF(!jfs.is_open(), "Failed to open " << outputPrefix << "_summary.json");
    jfs << std::fixed << std::setprecision(4);
    jfs << "{\n";
    jfs << "  \"git_commit\": \"" << gitCommit << "\",\n";
    jfs << "  \"scenario\": \"" << scenario << "\",\n";
    jfs << "  \"algo\": \"" << algo << "\",\n";
    jfs << "  \"rng_run\": " << RngSeedManager::GetRun() << ",\n";
    jfs << "  \"control_stas\": " << (controlStas ? "true" : "false") << ",\n";
    jfs << "  \"reset_on_handoff\": " << (resetOnHandoff ? "true" : "false") << ",\n";
    jfs << "  \"sim_time_s\": " << simTime << ",\n";
    jfs << "  \"warmup_s\": " << warmup << ",\n";
    jfs << "  \"tx_power_dbm\": " << txPower << ",\n";
    jfs << "  \"handoff_count\": " << handoffs.size() << ",\n";
    jfs << "  \"tcp\": {\n";
    jfs << "    \"total_mbps\": " << tcpTotalMbps << ",\n";
    jfs << "    \"down_mbps\": " << tcpDownMbps << ",\n";
    jfs << "    \"up_mbps\": " << tcpUpMbps << ",\n";
    jfs << "    \"neighbor_mbps\": " << neighborTcpMbps << "\n";
    jfs << "  },\n";
    jfs << "  \"ampdu\": {\n";
    jfs << "    \"scope\": \"" << (scenario == "s3" ? "active_voip_ap" : "all_controlled_aps")
        << "\",\n";
    jfs << "    \"samples\": " << ampduStats.samples << ",\n";
    jfs << "    \"mean_bytes\": " << ampduStats.meanBytes << ",\n";
    jfs << "    \"oscillation_bytes\": " << ampduStats.oscillationBytes << ",\n";
    jfs << "    \"min_ratio_pct\": " << ampduStats.minRatioPct << "\n";
    jfs << "  },\n";
    jfs << "  \"chunks_4k\": {\n";
    jfs << "    \"total\": " << totalChunks << ",\n";
    jfs << "    \"on_time\": " << onTimeChunks << ",\n";
    jfs << "    \"rebuffer_free_pct\": "
        << (totalChunks > 0 ? (100.0 * static_cast<double>(onTimeChunks) / totalChunks) : 0.0)
        << ",\n";
    jfs << "    \"mean_duration_s\": "
        << (totalChunks > 0 ? (chunkDurSum / static_cast<double>(totalChunks)) : 0.0) << "\n";
    jfs << "  },\n";
    jfs << "  \"udp_aggregates\": {\n";
    std::size_t aggIdx = 0;
    for (const auto& [groupName, s] : aggSummaries)
    {
        jfs << "    \"" << groupName << "\": {\n";
        writeFlowJson(jfs, s);
        jfs << "    }" << (++aggIdx < aggSummaries.size() ? "," : "") << "\n";
    }
    jfs << "  },\n";
    jfs << "  \"udp_flows\": {\n";
    std::size_t flowIdx = 0;
    for (const auto& [label, s] : pktSummaries)
    {
        jfs << "    \"" << label << "\": {\n";
        writeFlowJson(jfs, s);
        jfs << "    }" << (++flowIdx < pktSummaries.size() ? "," : "") << "\n";
    }
    jfs << "  }\n";
    jfs << "}\n";
    jfs.close();

    std::cout << "[" << scenario << "/" << algo << " seed=" << RngSeedManager::GetRun()
              << "] TCP=" << std::fixed << std::setprecision(2) << tcpTotalMbps
              << " Mbps, handoffs=" << handoffs.size() << ", ampdu_mean=" << ampduStats.meanBytes
              << " B" << std::endl;

    Simulator::Destroy();
    return 0;
}
