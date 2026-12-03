/*
 * Experiments of the paper (refactored from wifi-central-controlled-aggregation_v199.cc):
 *
 *   J. Saldana, O. Topal, J. Ruiz-Mas, J. Fernandez-Navajas, "Finding the Sweet
 *   Spot for Frame Aggregation in 802.11 WLANs," IEEE Communications Letters,
 *   vol. 25, no. 4, pp. 1368-1372, April 2021. doi: 10.1109/LCOMM.2020.3044231
 *
 * A grid of APs (802.11ac, SpectrumWifiPhy) bridged to a CSMA hub; a router
 * behind the hub connects one server per STA over point-to-point links. Each
 * STA runs one application: VoIP upload / download (G.729, UDP) or TCP upload /
 * download (BulkSend). STAs can move; when a STA is de-associated it is moved
 * to the channel of the nearest AP (handoff).
 *
 * Every timeMonitorKPIs seconds a central controller reads the latency of the
 * VoIP flows of each AP and sets the AP's maximum A-MPDU size with the
 * algorithm given by --algo (see lib/ampdu-controller.h).
 *
 * Node ids: APs 0..A-1, STAs A..A+S-1, servers, router, hub.
 *
 * Output files (in the current directory):
 *   <name>_<surname>_KPIs.txt          per-interval KPIs of every flow
 *   <name>_<surname>_AMPDUvalues.txt   every A-MPDU decision (dynamic algorithms)
 *   <name>_<surname>_positions.txt     STA positions and associations
 *   <name>_<surname>_flows.txt         per-flow results (appended)
 *   <name>_average.txt                 one line per run (appended)
 *   <name>_<surname>-mobility.txt      ns-3 mobility trace (--writeMobility=1)
 *
 * Differences with v199: only what the paper uses is kept (802.11ac,
 * SpectrumWifiPhy, Nist error model, topology 2, no video, no pcap). The
 * object creation order is the same as in v199, so that the automatic random
 * stream numbers, and therefore the results for a given RngRun, are the same.
 */

#include "../lib/ampdu-controller.h"
#include "../lib/association-tracker.h"
#include "../lib/central-aggregation-manager.h"
#include "../lib/flow-kpi-monitor.h"
#include "../lib/result-writer.h"

#include "ns3/applications-module.h"
#include "ns3/bridge-helper.h"
#include "ns3/core-module.h"
#include "ns3/csma-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/friis-spectrum-propagation-loss.h"
#include "ns3/internet-module.h"
#include "ns3/ipv4-static-routing-helper.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/spectrum-module.h"
#include "ns3/wifi-module.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>

using namespace ns3;
using namespace sweetspot;

NS_LOG_COMPONENT_DEFINE("SweetSpotPaper");

namespace
{

const uint16_t PORT_VOIP_UPLOAD = 10000;   ///< first port of the VoIP upload flows
const uint16_t PORT_VOIP_DOWNLOAD = 20000; ///< first port of the VoIP download flows
const uint16_t PORT_TCP_UPLOAD = 30000;    ///< first port of the TCP upload flows
const uint16_t PORT_TCP_DOWNLOAD = 40000;  ///< first port of the TCP download flows

const uint32_t MTU = 1500;              ///< MTU [bytes]
const uint32_t MAX_AMPDU_80211AC = 65535; ///< largest maximum A-MPDU size accepted [bytes]
const double START_TIME = 1.0;          ///< applications start [s]; they run simulationTime seconds

const uint32_t VOIP_PAYLOAD = 32;   ///< G.729a with 2 samples per packet, plus RTP [bytes]
const double VOIP_INTERVAL = 0.02;  ///< VoIP inter-packet time [s]
const uint8_t TOS_VO = 0xc0;        ///< AC_VO
const uint8_t TOS_BE = 0x00;        ///< AC_BE

/// Channel numbers by channel width.
const std::vector<uint16_t> CHANNELS_20MHZ = {36,  40,  44,  48,  52,  56,  60,  64,  100,
                                              104, 108, 112, 116, 120, 124, 128, 132, 136,
                                              140, 144, 149, 153, 157, 161, 165, 169, 173,
                                              184, 188, 192, 196, 8,   12,  16};
const std::vector<uint16_t> CHANNELS_40MHZ = {38, 46, 54, 62, 102, 110, 118, 126, 134, 142, 151, 159};
const std::vector<uint16_t> CHANNELS_80MHZ = {42, 58, 106, 122, 138, 155};
const std::vector<uint16_t> CHANNELS_160MHZ = {50, 114};

/// Command line parameters.
struct Params
{
    double simulationTime = 10.0;
    double timeMonitorKPIs = 0.25;
    uint16_t numberVoIPupload = 0;
    uint16_t numberVoIPdownload = 0;
    uint16_t numberTCPupload = 0;
    uint16_t numberTCPdownload = 0;

    uint32_t number_of_APs = 4;
    uint32_t number_of_APs_per_row = 2;
    double distance_between_APs = 50.0;
    double distanceToBorder = 0.0;   // 0: half the distance between APs
    uint32_t number_of_STAs_per_row = 0;
    double distance_between_STAs = 0.0; // 0: the distance between APs
    uint32_t nodeMobility = 0;
    double constantSpeed = 3.5;

    double arpAliveTimeout = 5.0;
    double arpDeadTimeout = 0.1;
    uint16_t arpMaxRetries = 30;

    std::string algo = "always";
    uint32_t maxAmpduSize = MAX_AMPDU_80211AC;
    double latencyBudget = 0.004;
    uint32_t stepAdjustAmpdu = 3000;
    double m2Increase = 2.0;
    double m2Decrease = 0.618;
    bool controlStas = true;

    uint32_t TcpPayloadSize = MTU - 52;
    std::string TcpVariant = "TcpNewReno";
    bool prioritiesEnabled = false;
    uint32_t numChannels = 4;
    uint32_t channelWidth = 20;
    std::string rateModel = "Ideal";
    uint32_t RtsCtsThreshold = 999999;
    double powerLevel = 30.0;
    uint32_t propagationLossModel = 0;

    bool writeMobility = false;
    uint32_t verboseLevel = 0;
    uint32_t printSeconds = 0;
    std::string outputFileName;
    std::string outputFileSurname;

    /// @return number of STAs (one application each)
    uint32_t NumStas() const
    {
        return numberVoIPupload + numberVoIPdownload + numberTCPupload + numberTCPdownload;
    }
};

/**
 * @param argc argc
 * @param argv argv
 * @return the parsed parameters
 */
Params
ParseCommandLine(int argc, char* argv[])
{
    Params p;
    CommandLine cmd(__FILE__);
    cmd.AddValue("simulationTime", "Duration of the traffic [s]", p.simulationTime);
    cmd.AddValue("timeMonitorKPIs", "Interval to monitor the KPIs and run the controller [s]", p.timeMonitorKPIs);
    cmd.AddValue("numberVoIPupload", "Number of STAs running VoIP upload", p.numberVoIPupload);
    cmd.AddValue("numberVoIPdownload", "Number of STAs running VoIP download", p.numberVoIPdownload);
    cmd.AddValue("numberTCPupload", "Number of STAs running TCP upload", p.numberTCPupload);
    cmd.AddValue("numberTCPdownload", "Number of STAs running TCP download", p.numberTCPdownload);
    cmd.AddValue("number_of_APs", "Number of APs", p.number_of_APs);
    cmd.AddValue("number_of_APs_per_row", "Number of APs per row", p.number_of_APs_per_row);
    cmd.AddValue("distance_between_APs", "Distance between APs [m]", p.distance_between_APs);
    cmd.AddValue("distanceToBorder", "Distance from the outer APs to the border of the area where STAs move [m]", p.distanceToBorder);
    cmd.AddValue("number_of_STAs_per_row", "STAs per row (static and linear mobility only)", p.number_of_STAs_per_row);
    cmd.AddValue("distance_between_STAs", "Initial distance between STAs (static and linear mobility) [m]", p.distance_between_STAs);
    cmd.AddValue("nodeMobility", "STA mobility: 0 static; 1 linear; 2 random walk", p.nodeMobility);
    cmd.AddValue("constantSpeed", "STA speed (linear and random walk) [m/s]", p.constantSpeed);
    cmd.AddValue("arpAliveTimeout", "ARP alive timeout [s]", p.arpAliveTimeout);
    cmd.AddValue("arpDeadTimeout", "ARP dead timeout [s]", p.arpDeadTimeout);
    cmd.AddValue("arpMaxRetries", "ARP max retries", p.arpMaxRetries);
    cmd.AddValue("algo", "A-MPDU algorithm: noagg, always, m1 (Method #1), m2 (Method #2)", p.algo);
    cmd.AddValue("maxAmpduSize", "Maximum A-MPDU size [bytes]", p.maxAmpduSize);
    cmd.AddValue("latencyBudget", "Latency budget of the VoIP flows [s] (m1, m2)", p.latencyBudget);
    cmd.AddValue("stepAdjustAmpdu", "A-MPDU increase step [bytes]; the decrease is 10 times larger (m1)", p.stepAdjustAmpdu);
    cmd.AddValue("m2Increase", "A-MPDU factor below the latency budget (m2)", p.m2Increase);
    cmd.AddValue("m2Decrease", "A-MPDU factor at or above the latency budget (m2)", p.m2Decrease);
    cmd.AddValue("controlStas", "Also apply the AP's A-MPDU size to its non-VoIP STAs", p.controlStas);
    cmd.AddValue("TcpPayloadSize", "TCP payload size [bytes]", p.TcpPayloadSize);
    cmd.AddValue("TcpVariant", "TcpNewReno, TcpHighSpeed or TcpWestwoodPlus", p.TcpVariant);
    cmd.AddValue("prioritiesEnabled", "Send VoIP in AC_VO (otherwise everything is AC_BE)", p.prioritiesEnabled);
    cmd.AddValue("numChannels", "Number of channels used by the APs", p.numChannels);
    cmd.AddValue("channelWidth", "Channel width [MHz]: 20, 40, 80, 160", p.channelWidth);
    cmd.AddValue("rateModel", "Rate control: Constant, Ideal, Minstrel", p.rateModel);
    cmd.AddValue("RtsCtsThreshold", "RTS/CTS threshold [bytes]: 0 always, 999999 never", p.RtsCtsThreshold);
    cmd.AddValue("powerLevel", "Transmission power [dBm]", p.powerLevel);
    cmd.AddValue("propagationLossModel", "0 LogDistance; 1 Friis; 2 FriisSpectrum", p.propagationLossModel);
    cmd.AddValue("writeMobility", "Write the ns-3 mobility trace", p.writeMobility);
    cmd.AddValue("verboseLevel", "Verbose level", p.verboseLevel);
    cmd.AddValue("printSeconds", "Print the simulation time every printSeconds (0: never)", p.printSeconds);
    cmd.AddValue("outputFileName", "First part of the output file names", p.outputFileName);
    cmd.AddValue("outputFileSurname", "Second part of the output file names", p.outputFileSurname);
    cmd.Parse(argc, argv);

    if (p.distance_between_STAs == 0.0)
    {
        p.distance_between_STAs = p.distance_between_APs;
    }
    if (p.distanceToBorder == 0.0)
    {
        p.distanceToBorder = 0.5 * p.distance_between_APs;
    }
    return p;
}

/**
 * @param width channel width [MHz]
 * @return the channel numbers of that width; empty if the width is not valid
 */
std::vector<uint16_t>
ChannelsOfWidth(uint32_t width)
{
    switch (width)
    {
    case 20:
        return CHANNELS_20MHZ;
    case 40:
        return CHANNELS_40MHZ;
    case 80:
        return CHANNELS_80MHZ;
    case 160:
        return CHANNELS_160MHZ;
    default:
        return {};
    }
}

/**
 * @param p parameters
 * @param controller the A-MPDU algorithm, nullptr if --algo is unknown
 * @return an error message, or "" if the parameters are valid
 */
std::string
Validate(const Params& p, const AmpduController* controller)
{
    if (controller == nullptr)
    {
        return "unknown --algo=" + p.algo;
    }
    if (p.maxAmpduSize > MAX_AMPDU_80211AC)
    {
        return "maxAmpduSize must be <= 65535";
    }
    if (controller->IsDynamic())
    {
        if (p.timeMonitorKPIs <= 0)
        {
            return "a dynamic algorithm needs timeMonitorKPIs > 0";
        }
        if (p.latencyBudget <= 0)
        {
            return "a dynamic algorithm needs latencyBudget > 0";
        }
        if (p.numberVoIPupload + p.numberVoIPdownload == 0)
        {
            return "a dynamic algorithm needs at least one VoIP STA";
        }
    }
    if (p.rateModel != "Constant" && p.rateModel != "Ideal" && p.rateModel != "Minstrel")
    {
        return "rateModel must be Constant, Ideal or Minstrel";
    }
    if (p.TcpVariant != "TcpNewReno" && p.TcpVariant != "TcpHighSpeed" &&
        p.TcpVariant != "TcpWestwoodPlus")
    {
        return "TcpVariant must be TcpNewReno, TcpHighSpeed or TcpWestwoodPlus";
    }
    if (p.number_of_APs_per_row == 0 || p.number_of_APs % p.number_of_APs_per_row != 0)
    {
        return "number_of_APs must be a multiple of number_of_APs_per_row";
    }
    if (p.nodeMobility > 2)
    {
        return "nodeMobility must be 0, 1 or 2";
    }
    if (p.nodeMobility < 2 && p.number_of_STAs_per_row == 0)
    {
        return "static and linear mobility need number_of_STAs_per_row";
    }
    if (p.nodeMobility == 2 && p.number_of_STAs_per_row != 0)
    {
        return "number_of_STAs_per_row cannot be used with random mobility";
    }
    std::vector<uint16_t> channels = ChannelsOfWidth(p.channelWidth);
    if (channels.empty())
    {
        return "channelWidth must be 20, 40, 80 or 160";
    }
    if (p.numChannels == 0 || p.numChannels > channels.size())
    {
        return "numChannels must be between 1 and " + std::to_string(channels.size()) +
               " for this channel width";
    }
    if (p.propagationLossModel > 2)
    {
        return "propagationLossModel must be 0, 1 or 2";
    }
    return "";
}

/**
 * Install the STA mobility models (v199 nodeMobility 0, 1, 2).
 *
 * @param p parameters
 * @param mobility helper, already used for the APs
 * @param staNodes STAs
 */
void
InstallStaMobility(const Params& p, MobilityHelper& mobility, NodeContainer staNodes)
{
    // first STA 5 m above the first AP (at the origin)
    const double xFirstSta = 0.0;
    const double yFirstSta = 5.0;

    if (p.nodeMobility == 0)
    {
        mobility.SetPositionAllocator("ns3::GridPositionAllocator",
                                      "MinX", DoubleValue(xFirstSta),
                                      "MinY", DoubleValue(yFirstSta),
                                      "DeltaX", DoubleValue(p.distance_between_STAs),
                                      "DeltaY", DoubleValue(p.distance_between_STAs),
                                      "GridWidth", UintegerValue(p.number_of_STAs_per_row),
                                      "LayoutType", StringValue("RowFirst"));
        mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        mobility.Install(staNodes);
    }
    else if (p.nodeMobility == 1)
    {
        mobility.SetPositionAllocator("ns3::GridPositionAllocator",
                                      "MinX", DoubleValue(xFirstSta),
                                      "MinY", DoubleValue(yFirstSta),
                                      "DeltaX", DoubleValue(p.distance_between_STAs),
                                      "DeltaY", DoubleValue(1),
                                      "GridWidth", UintegerValue(p.number_of_STAs_per_row),
                                      "LayoutType", StringValue("RowFirst"));
        mobility.SetMobilityModel("ns3::ConstantVelocityMobilityModel");
        mobility.Install(staNodes);
        for (uint32_t j = 0; j < staNodes.GetN(); ++j)
        {
            staNodes.Get(j)->GetObject<ConstantVelocityMobilityModel>()->SetVelocity(
                Vector(p.constantSpeed, 0.0, 0.0));
        }
    }
    else
    {
        // random walk inside the rectangle covered by the APs plus distanceToBorder
        const double xMin = -p.distanceToBorder;
        const double xMax = (p.number_of_APs_per_row - 1) * p.distance_between_APs + p.distanceToBorder;
        const double yMin = -p.distanceToBorder;
        const double yMax = (p.number_of_APs / p.number_of_APs_per_row - 1) * p.distance_between_APs +
                            p.distanceToBorder;

        std::ostringstream x;
        x << "ns3::UniformRandomVariable[Min=" << xMin << "|Max=" << xMax << "]";
        std::ostringstream y;
        y << "ns3::UniformRandomVariable[Min=" << yMin << "|Max=" << yMax << "]";
        mobility.SetPositionAllocator("ns3::RandomRectanglePositionAllocator",
                                      "X", StringValue(x.str()),
                                      "Y", StringValue(y.str()));

        std::ostringstream speed;
        speed << "ns3::ConstantRandomVariable[Constant=" << p.constantSpeed << "]";
        std::ostringstream bounds;
        bounds << xMin << "|" << xMax << "|" << yMin << "|" << yMax;
        mobility.SetMobilityModel("ns3::RandomWalk2dMobilityModel",
                                  "Mode", StringValue("Time"),
                                  "Time", StringValue("5s"), // new direction every 5 s
                                  "Speed", StringValue(speed.str()),
                                  "Bounds", StringValue(bounds.str()));
        mobility.Install(staNodes);
    }
}

/// Periodic writer of the positions file.
struct PositionLogger
{
    const AssociationTracker* tracker; ///< association state
    std::vector<uint16_t> ports;       ///< destination port of the flow of each STA
    Time interval;                     ///< period
    std::ofstream file;                ///< positions file

    /// Write one line per STA and reschedule.
    void Write()
    {
        for (uint32_t s = 0; s < tracker->GetNStas(); ++s)
        {
            const StaInfo& sta = tracker->GetSta(s);
            Vector posSta = sta.node->GetObject<MobilityModel>()->GetPosition();
            uint32_t nearest = tracker->GetNearestAp(sta.node);
            Vector posNearest = tracker->GetAp(nearest).node->GetObject<MobilityModel>()->GetPosition();
            // as v199, a STA that is not associated is reported as associated to AP 0
            uint32_t myAp = sta.apIndex < 0 ? 0 : sta.apIndex;
            Vector posMyAp = tracker->GetAp(myAp).node->GetObject<MobilityModel>()->GetPosition();

            file << Simulator::Now().GetSeconds() << "\t" << sta.node->GetId() << "\t" << ports[s]
                 << "\t" << posSta.x << "\t" << posSta.y << "\t"
                 << tracker->GetAp(nearest).node->GetId() << "\t" << posNearest.x << "\t"
                 << posNearest.y << "\t" << CalculateDistance(posSta, posNearest) << "\t" << myAp
                 << "\t" << posMyAp.x << "\t" << posMyAp.y << "\t"
                 << CalculateDistance(posSta, posMyAp) << "\t\n";
        }
        file.flush();
        Simulator::Schedule(interval, &PositionLogger::Write, this);
    }
};

/**
 * Print the simulation time periodically.
 *
 * @param period period [s]
 * @param label printed after the time
 */
void
PrintTime(double period, std::string label)
{
    std::cout << Simulator::Now().GetSeconds() << "\t" << label << std::endl;
    Simulator::Schedule(Seconds(period), &PrintTime, period, label);
}

} // namespace

int
main(int argc, char* argv[])
{
    Params p = ParseCommandLine(argc, argv);

    ControllerParams cp;
    cp.latencyBudget = p.latencyBudget;
    cp.minAmpdu = MTU + 100;
    cp.maxAmpdu = p.maxAmpduSize;
    cp.step = p.stepAdjustAmpdu;
    cp.m2Increase = p.m2Increase;
    cp.m2Decrease = p.m2Decrease;
    // only used to validate and to know the initial size; each AP gets its own below
    std::unique_ptr<AmpduController> algo = CreateController(p.algo, cp);

    std::string error = Validate(p, algo.get());
    if (!error.empty())
    {
        std::cerr << "INPUT PARAMETER ERROR: " << error << std::endl;
        return 1;
    }
    const bool dynamic = algo->IsDynamic();
    const uint32_t initialAmpdu = algo->GetInitialSize();
    const std::vector<uint16_t> channels = ChannelsOfWidth(p.channelWidth);
    const uint32_t numStas = p.NumStas();
    const std::string prefix = p.outputFileName + "_" + p.outputFileSurname;

    if (p.verboseLevel > 0)
    {
        LogComponentEnable("SweetSpotPaper", LOG_LEVEL_INFO);
        std::cout << "Algorithm: " << p.algo << ", initial A-MPDU " << initialAmpdu << " bytes\n";
    }

    Config::SetDefault("ns3::ArpCache::AliveTimeout", TimeValue(Seconds(p.arpAliveTimeout)));
    Config::SetDefault("ns3::ArpCache::DeadTimeout", TimeValue(Seconds(p.arpDeadTimeout)));
    Config::SetDefault("ns3::ArpCache::MaxRetries", UintegerValue(p.arpMaxRetries));

    /******** nodes ********/
    NodeContainer apNodes;
    NodeContainer staNodes;
    NodeContainer serverNodes; // server i talks to STA i
    NodeContainer routerNode;
    NodeContainer csmaHubNode;
    apNodes.Create(p.number_of_APs);
    staNodes.Create(numStas);
    serverNodes.Create(numStas);
    routerNode.Create(1);
    csmaHubNode.Create(1);

    InternetStackHelper stack;
    stack.Install(staNodes);
    stack.Install(serverNodes);
    stack.Install(routerNode);

    Ipv4AddressHelper segmentA; // STAs and the AP side of the router
    segmentA.SetBase("10.0.0.0", "255.255.0.0");
    Ipv4AddressHelper segmentB; // servers, behind the router
    segmentB.SetBase("10.1.0.0", "255.255.0.0");

    /******** mobility ********/
    MobilityHelper mobility;
    mobility.SetPositionAllocator("ns3::GridPositionAllocator",
                                  "MinX", DoubleValue(0.0),
                                  "MinY", DoubleValue(0.0),
                                  "DeltaX", DoubleValue(p.distance_between_APs),
                                  "DeltaY", DoubleValue(p.distance_between_APs),
                                  "GridWidth", UintegerValue(p.number_of_APs_per_row),
                                  "LayoutType", StringValue("RowFirst"));
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(apNodes);
    InstallStaMobility(p, mobility, staNodes);

    AssociationTracker tracker(p.verboseLevel);

    // destination port and application of the flow of each STA
    std::vector<uint16_t> staPorts;
    std::vector<AppType> staApps;
    for (uint16_t i = 0; i < p.numberVoIPupload; ++i)
    {
        staPorts.push_back(PORT_VOIP_UPLOAD + i);
        staApps.push_back(AppType::VOIP_UPLOAD);
    }
    for (uint16_t i = 0; i < p.numberVoIPdownload; ++i)
    {
        staPorts.push_back(PORT_VOIP_DOWNLOAD + i);
        staApps.push_back(AppType::VOIP_DOWNLOAD);
    }
    for (uint16_t i = 0; i < p.numberTCPupload; ++i)
    {
        staPorts.push_back(PORT_TCP_UPLOAD + i);
        staApps.push_back(AppType::TCP_UPLOAD);
    }
    for (uint16_t i = 0; i < p.numberTCPdownload; ++i)
    {
        staPorts.push_back(PORT_TCP_DOWNLOAD + i);
        staApps.push_back(AppType::TCP_DOWNLOAD);
    }

    PositionLogger positions;
    if (p.timeMonitorKPIs > 0)
    {
        positions.tracker = &tracker;
        positions.ports = staPorts;
        positions.interval = Seconds(p.timeMonitorKPIs);
        positions.file.open(prefix + "_positions.txt", std::ofstream::out | std::ofstream::trunc);
        positions.file << "timestamp [s]\tSTA ID\tdestinationPort\tSTA x [m]\tSTA y [m]\t"
                       << "Nearest AP ID\tAP x [m]\tAP y [m]\tdistance STA-nearest AP [m]\t"
                       << "Associated to AP ID\tAP x [m]\tAP y [m]\tdistance STA-my AP [m]\t\n";
        Simulator::Schedule(Seconds(START_TIME + p.timeMonitorKPIs), &PositionLogger::Write, &positions);
    }

    /******** Wi-Fi ********/
    Config::SetDefault("ns3::WifiPhy::RxSensitivity", DoubleValue(-95.0));
    Ptr<MultiModelSpectrumChannel> spectrumChannel = CreateObject<MultiModelSpectrumChannel>();
    if (p.propagationLossModel == 0)
    {
        spectrumChannel->AddPropagationLossModel(CreateObject<LogDistancePropagationLossModel>());
    }
    else if (p.propagationLossModel == 1)
    {
        spectrumChannel->AddPropagationLossModel(CreateObject<FriisPropagationLossModel>());
    }
    else
    {
        spectrumChannel->AddSpectrumPropagationLossModel(
            CreateObject<FriisSpectrumPropagationLossModel>());
    }
    spectrumChannel->SetPropagationDelayModel(CreateObject<ConstantSpeedPropagationDelayModel>());

    SpectrumWifiPhyHelper spectrumPhy;
    spectrumPhy.SetChannel(spectrumChannel);
    spectrumPhy.SetErrorRateModel("ns3::NistErrorRateModel");
    spectrumPhy.Set("TxPowerStart", DoubleValue(p.powerLevel));
    spectrumPhy.Set("TxPowerEnd", DoubleValue(p.powerLevel));
    // Unused, but v199 creates it: creating it takes a random stream number, so it is
    // kept to obtain the same results as v199 for the same RngRun.
    CreateObject<SpectrumWifiPhy>();

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ac);
    if (p.rateModel == "Constant")
    {
        wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager",
                                     "DataMode", StringValue("HtMcs7"),
                                     "ControlMode", StringValue("HtMcs0"),
                                     "RtsCtsThreshold", UintegerValue(p.RtsCtsThreshold));
    }
    else if (p.rateModel == "Ideal")
    {
        wifi.SetRemoteStationManager("ns3::IdealWifiManager",
                                     "RtsCtsThreshold", UintegerValue(p.RtsCtsThreshold));
    }
    else
    {
        wifi.SetRemoteStationManager("ns3::MinstrelHtWifiManager",
                                     "RtsCtsThreshold", UintegerValue(p.RtsCtsThreshold),
                                     "PrintStats", BooleanValue(false));
    }

    WifiMacHelper wifiMac;
    std::vector<Ptr<NetDevice>> apWifiDevices;
    for (uint32_t i = 0; i < p.number_of_APs; ++i)
    {
        // v199 draws a random number per AP to decide whether it aggregates
        // (rateAPsWithAMPDUenabled); kept for the random stream numbering, see above.
        CreateObject<UniformRandomVariable>()->GetValue();

        std::ostringstream ssid;
        ssid << "wifi-default-" << i; // one SSID per AP
        wifiMac.SetType("ns3::ApWifiMac",
                        "Ssid", SsidValue(Ssid(ssid.str())),
                        "QosSupported", BooleanValue(true),
                        "BeaconGeneration", BooleanValue(true),
                        "BE_MaxAmpduSize", UintegerValue(initialAmpdu),
                        "BK_MaxAmpduSize", UintegerValue(initialAmpdu),
                        "VI_MaxAmpduSize", UintegerValue(initialAmpdu),
                        "VO_MaxAmpduSize", UintegerValue(initialAmpdu));

        uint16_t channel = channels[i % p.numChannels];
        spectrumPhy.Set("ChannelSettings", StringValue(ChannelSettingsStr(channel, p.channelWidth)));
        NetDeviceContainer dev = wifi.Install(spectrumPhy, wifiMac, apNodes.Get(i));
        apWifiDevices.push_back(dev.Get(0));
        tracker.AddAp(apNodes.Get(i), dev.Get(0), channel, initialAmpdu);

        if (p.verboseLevel > 0)
        {
            std::cout << "AP  #" << i << "\tMAC " << dev.Get(0)->GetAddress() << "\tchannel "
                      << channel << "\tA-MPDU " << initialAmpdu << '\n';
        }
    }

    Ssid staSsid; // empty: the STAs send broadcast association requests
    std::vector<Ptr<NetDevice>> staWifiDevices;
    Ipv4InterfaceContainer staInterfaces;
    for (uint32_t j = 0; j < numStas; ++j)
    {
        if (dynamic)
        {
            // VoIP STAs never aggregate; the others start at the maximum
            uint32_t staAmpdu = IsVoip(staApps[j]) ? 0 : p.maxAmpduSize;
            wifiMac.SetType("ns3::StaWifiMac",
                            "Ssid", SsidValue(staSsid),
                            "QosSupported", BooleanValue(true),
                            "BE_MaxAmpduSize", UintegerValue(staAmpdu),
                            "BK_MaxAmpduSize", UintegerValue(staAmpdu),
                            "VI_MaxAmpduSize", UintegerValue(staAmpdu),
                            "VO_MaxAmpduSize", UintegerValue(staAmpdu));
        }
        else
        {
            wifiMac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(staSsid));
        }

        // a STA only scans its own channel: start on the channel of the nearest AP
        uint32_t nearest = tracker.GetNearestAp(staNodes.Get(j));
        uint16_t channel = tracker.GetAp(nearest).channel;
        spectrumPhy.Set("ChannelSettings", StringValue(ChannelSettingsStr(channel, p.channelWidth)));
        NetDeviceContainer dev = wifi.Install(spectrumPhy, wifiMac, staNodes.Get(j));
        staWifiDevices.push_back(dev.Get(0));
        staInterfaces.Add(segmentA.Assign(dev));

        if (p.verboseLevel > 0)
        {
            std::cout << "STA #" << staNodes.Get(j)->GetId() << "\tIP "
                      << staInterfaces.GetAddress(j) << "\tMAC " << dev.Get(0)->GetAddress()
                      << "\tchannel " << channel << "\tnear AP #" << nearest << '\n';
        }
    }
    tracker.EnableChannelSwitchOnDeassoc(p.numChannels > 1, p.channelWidth);

    /******** wired backbone: APs - CSMA hub - router - servers ********/
    CsmaHelper csma;
    csma.SetChannelAttribute("DataRate", DataRateValue(100000000000)); // 100 Gbps
    csma.SetChannelAttribute("Delay", TimeValue(NanoSeconds(6560)));
    NetDeviceContainer apCsmaDevices;
    NetDeviceContainer csmaHubDevices;
    for (uint32_t i = 0; i < p.number_of_APs; i++)
    {
        NetDeviceContainer link = csma.Install(NodeContainer(apNodes.Get(i), csmaHubNode));
        apCsmaDevices.Add(link.Get(0));
        csmaHubDevices.Add(link.Get(1));
    }
    NetDeviceContainer routerDeviceToAps;
    {
        NetDeviceContainer link = csma.Install(NodeContainer(routerNode.Get(0), csmaHubNode));
        routerDeviceToAps.Add(link.Get(0));
        csmaHubDevices.Add(link.Get(1));
    }
    Ipv4InterfaceContainer routerInterfaceToAps = segmentA.Assign(routerDeviceToAps);

    BridgeHelper bridgeAps;
    for (uint32_t i = 0; i < p.number_of_APs; i++)
    {
        bridgeAps.Install(apNodes.Get(i), NetDeviceContainer(apWifiDevices[i], apCsmaDevices.Get(i)));
    }
    BridgeHelper bridgeHub;
    bridgeHub.Install(csmaHubNode.Get(0), csmaHubDevices);

    PointToPointHelper p2p;
    p2p.SetDeviceAttribute("DataRate", StringValue("10000Mbps"));
    p2p.SetChannelAttribute("Delay", StringValue("1ms"));
    NetDeviceContainer routerDeviceToServers;
    NetDeviceContainer serverDevices;
    for (uint32_t i = 0; i < numStas; i++)
    {
        NetDeviceContainer link = p2p.Install(NodeContainer(routerNode.Get(0), serverNodes.Get(i)));
        routerDeviceToServers.Add(link.Get(0));
        serverDevices.Add(link.Get(1));
    }
    Ipv4InterfaceContainer serverInterfaces = segmentB.Assign(serverDevices);
    segmentB.Assign(routerDeviceToServers);

    // STAs reach the servers through the router; router interface i + 2 leads to
    // server i (0 is the loopback, 1 the AP side)
    Ipv4StaticRoutingHelper routingHelper;
    Ptr<Ipv4> routerIpv4 = routerNode.Get(0)->GetObject<Ipv4>();
    Ipv4Address routerApSide = routerInterfaceToAps.GetAddress(0);
    for (uint32_t i = 0; i < numStas; i++)
    {
        routingHelper.GetStaticRouting(staNodes.Get(i)->GetObject<Ipv4>())
            ->AddNetworkRouteTo(Ipv4Address("10.1.0.0"), Ipv4Mask("255.255.0.0"), routerApSide, 1);
    }
    for (uint32_t i = 0; i < numStas; i++)
    {
        routingHelper.GetStaticRouting(serverNodes.Get(i)->GetObject<Ipv4>())
            ->AddNetworkRouteTo(Ipv4Address("10.0.0.0"),
                                Ipv4Mask("255.255.0.0"),
                                routerIpv4->GetAddress(i + 2, 0).GetLocal(),
                                1);
    }
    for (uint32_t i = 0; i < numStas; i++)
    {
        routingHelper.GetStaticRouting(routerIpv4)
            ->AddHostRouteTo(serverInterfaces.GetAddress(i), i + 2, 1);
    }

    for (uint32_t j = 0; j < numStas; ++j)
    {
        tracker.AddSta(staNodes.Get(j),
                       staWifiDevices[j],
                       staApps[j],
                       IsVoip(staApps[j]) ? 0 : p.maxAmpduSize);
    }

    /******** applications: STA j <-> server j, flow on port staPorts[j] ********/
    const Time start = Seconds(START_TIME);
    const Time stop = Seconds(START_TIME + p.simulationTime);
    const uint8_t voipTos = p.prioritiesEnabled ? TOS_VO : TOS_BE;

    uint32_t j = 0;
    for (; j < p.numberVoIPupload; ++j)
    {
        UdpServerHelper server(staPorts[j]);
        ApplicationContainer serverApp = server.Install(serverNodes.Get(j));
        serverApp.Start(Seconds(0.0));
        serverApp.Stop(stop);

        UdpClientHelper client(InetSocketAddress(serverInterfaces.GetAddress(j), staPorts[j]));
        client.SetAttribute("Tos", UintegerValue(voipTos));
        client.SetAttribute("MaxPackets", UintegerValue(4294967295U));
        client.SetAttribute("Interval", TimeValue(Seconds(VOIP_INTERVAL)));
        client.SetAttribute("PacketSize", UintegerValue(VOIP_PAYLOAD));
        ApplicationContainer clientApp = client.Install(staNodes.Get(j));
        clientApp.Start(start);
        clientApp.Stop(stop);
    }
    for (; j < p.numberVoIPupload + p.numberVoIPdownload; ++j)
    {
        UdpServerHelper server(staPorts[j]);
        ApplicationContainer serverApp = server.Install(staNodes.Get(j));
        serverApp.Start(Seconds(0.0));
        serverApp.Stop(stop);

        UdpClientHelper client(InetSocketAddress(staInterfaces.GetAddress(j), staPorts[j]));
        client.SetAttribute("Tos", UintegerValue(voipTos));
        client.SetAttribute("MaxPackets", UintegerValue(4294967295U));
        client.SetAttribute("Interval", TimeValue(Seconds(VOIP_INTERVAL)));
        client.SetAttribute("PacketSize", UintegerValue(VOIP_PAYLOAD));
        ApplicationContainer clientApp = client.Install(serverNodes.Get(j));
        clientApp.Start(start);
        clientApp.Stop(stop);
    }

    Config::SetDefault("ns3::TcpSocket::SegmentSize", UintegerValue(p.TcpPayloadSize));
    if (p.TcpVariant == "TcpNewReno")
    {
        Config::SetDefault("ns3::TcpL4Protocol::SocketType", TypeIdValue(TcpNewReno::GetTypeId()));
    }
    else if (p.TcpVariant == "TcpHighSpeed")
    {
        Config::SetDefault("ns3::TcpL4Protocol::SocketType", TypeIdValue(TcpHighSpeed::GetTypeId()));
    }
    else
    {
        Config::SetDefault("ns3::TcpL4Protocol::SocketType",
                           TypeIdValue(TcpWestwoodPlus::GetTypeId()));
        Config::SetDefault("ns3::TcpWestwoodPlus::FilterType", EnumValue(TcpWestwoodPlus::TUSTIN));
    }

    ApplicationContainer tcpSinks;
    ApplicationContainer tcpSenders;
    for (; j < numStas; ++j)
    {
        const bool upload = staApps[j] == AppType::TCP_UPLOAD;
        Ptr<Node> receiver = upload ? serverNodes.Get(j) : staNodes.Get(j);
        Ptr<Node> sender = upload ? staNodes.Get(j) : serverNodes.Get(j);
        Ipv4Address receiverAddress =
            upload ? serverInterfaces.GetAddress(j) : staInterfaces.GetAddress(j);

        PacketSinkHelper sink("ns3::TcpSocketFactory",
                              InetSocketAddress(Ipv4Address::GetAny(), staPorts[j]));
        tcpSinks.Add(sink.Install(receiver));

        BulkSendHelper bulk("ns3::TcpSocketFactory", InetSocketAddress(receiverAddress, staPorts[j]));
        bulk.SetAttribute("Tos", UintegerValue(TOS_BE));
        bulk.SetAttribute("MaxBytes", UintegerValue(0));
        bulk.SetAttribute("SendSize", UintegerValue(p.TcpPayloadSize));
        tcpSenders.Add(bulk.Install(sender));
    }
    tcpSinks.Start(Seconds(0.0));
    tcpSinks.Stop(stop);
    tcpSenders.Start(start);
    tcpSenders.Stop(stop);

    /******** monitoring and control ********/
    FlowKpiMonitor kpis(p.verboseLevel);
    kpis.Install(staNodes);
    kpis.Install(serverNodes);
    const char* labels[] = {"", "VoIP_upload", "VoIP_download", "TCP_upload", "TCP_download"};
    for (uint32_t s = 0; s < numStas; ++s)
    {
        kpis.RegisterFlow(staPorts[s], labels[static_cast<int>(staApps[s])], s);
    }

    std::unique_ptr<CentralAggregationManager> manager;
    if (p.timeMonitorKPIs > 0)
    {
        const Time interval = Seconds(p.timeMonitorKPIs);
        // same instants as v199: sample, then 0.1 ms later log, then 0.1 ms later decide
        kpis.Start(start, interval, prefix + "_KPIs.txt", start + interval + Seconds(0.0001));
        if (dynamic)
        {
            manager = std::make_unique<CentralAggregationManager>(
                tracker,
                kpis,
                [&p, &cp]() { return CreateController(p.algo, cp); },
                p.verboseLevel);
            manager->SetControlStas(p.controlStas);
            manager->Start(start + interval + Seconds(0.0002), interval, prefix + "_AMPDUvalues.txt");
        }
    }

    if (p.writeMobility)
    {
        AsciiTraceHelper ascii;
        MobilityHelper::EnableAsciiAll(ascii.CreateFileStream(prefix + "-mobility.txt"));
    }
    if (p.printSeconds > 0)
    {
        Simulator::Schedule(Seconds(0.0), &PrintTime, p.printSeconds, prefix);
    }

    NS_LOG_INFO("Run simulation");
    Simulator::Stop(stop);
    Simulator::Run();

    ResultConfig rc;
    rc.outputFileName = p.outputFileName;
    rc.outputFileSurname = p.outputFileSurname;
    rc.simulationTime = p.simulationTime;
    rc.voipUpload = {PORT_VOIP_UPLOAD, p.numberVoIPupload};
    rc.voipDownload = {PORT_VOIP_DOWNLOAD, p.numberVoIPdownload};
    rc.tcpUpload = {PORT_TCP_UPLOAD, p.numberTCPupload};
    rc.tcpDownload = {PORT_TCP_DOWNLOAD, p.numberTCPdownload};
    rc.verbose = p.verboseLevel;
    WriteResults(kpis.GetMonitor(), kpis.GetClassifier(), rc);

    Simulator::Destroy();
    return 0;
}
