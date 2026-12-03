#include "result-writer.h"

#include "ns3/abort.h"

#include <fstream>
#include <iostream>
#include <sstream>

using namespace ns3;

namespace sweetspot
{

namespace
{

/// Totals of the VoIP flows of one direction.
struct VoipTotals
{
    uint32_t flows = 0;     ///< number of flows
    uint32_t txPackets = 0; ///< sent packets
    uint32_t rxPackets = 0; ///< received packets
    double delay = 0;       ///< sum of the delays [s]
    double jitter = 0;      ///< sum of the jitters [s]

    /// @param st statistics of one flow
    void Add(const FlowMonitor::FlowStats& st)
    {
        flows++;
        txPackets += st.txPackets;
        rxPackets += st.rxPackets;
        delay += st.delaySum.GetSeconds();
        jitter += st.jitterSum.GetSeconds();
    }
};

/// Totals of the TCP flows of one direction.
struct TcpTotals
{
    uint32_t flows = 0;    ///< number of flows
    double throughput = 0; ///< sum of the throughputs [bps]
};

/**
 * Append the line of a flow to the flows file (v199 print_stats()).
 *
 * @param ofs flows file
 * @param flowId flow description (id, protocol, addresses, ports, application)
 * @param st flow statistics
 * @param simulationTime duration of the traffic [s]
 */
void
WriteFlowLine(std::ofstream& ofs,
              const std::string& flowId,
              const FlowMonitor::FlowStats& st,
              double simulationTime)
{
    ofs << flowId << "\t" << st.txPackets << "\t" << st.txBytes << "\t"
        << st.txBytes * 8.0 / simulationTime << "\t" << st.rxPackets << "\t" << st.rxBytes << "\t"
        << st.txPackets - st.rxPackets << "\t" << st.rxBytes * 8.0 / simulationTime << "\t";
    if (st.rxPackets > 0)
    {
        ofs << (st.delaySum.GetSeconds() / st.rxPackets) << "\t";
        if (st.rxPackets > 1)
        {
            ofs << (st.jitterSum.GetSeconds() / (st.rxPackets - 1.0)) << "\t";
        }
        else
        {
            ofs << "\t";
        }
        ofs << st.timesForwarded / st.rxPackets + 1 << "\t";
    }
    else
    {
        ofs << "\t\t\t";
    }
    ofs << simulationTime << "\n";
}

/**
 * Append the VoIP columns of one direction to the average file.
 *
 * @param ofs average file
 * @param direction "upload" or "download"
 * @param t totals
 */
void
WriteVoipColumns(std::ofstream& ofs, const std::string& direction, const VoipTotals& t)
{
    ofs << "Number VoIP " << direction << " flows\t" << t.flows << "\t";
    ofs << "Average VoIP " << direction << " latency [s]\t";
    if (t.rxPackets > 0)
    {
        ofs << t.delay / t.rxPackets;
    }
    ofs << "\tAverage VoIP " << direction << " jitter [s]\t";
    if (t.rxPackets > 0)
    {
        ofs << t.jitter / t.rxPackets;
    }
    ofs << "\tAverage VoIP " << direction << " loss rate\t";
    if (t.txPackets > 0)
    {
        ofs << 1.0 - (double(t.rxPackets) / double(t.txPackets));
    }
    ofs << "\t";
}

} // namespace

void
WriteResults(Ptr<FlowMonitor> monitor, Ptr<Ipv4FlowClassifier> classifier, const ResultConfig& config)
{
    monitor->CheckForLostPackets();

    const std::string prefix = config.outputFileName + "_" + config.outputFileSurname;
    std::ofstream flowsFile(prefix + "_flows.txt", std::ofstream::out | std::ofstream::app);
    // v199 writes the titles at the top of every run, even when appending
    flowsFile << "Flow_ID\tProtocol\tsource_Address\tsource_Port\tdestination_Address\t"
              << "destination_Port\tNum_Tx_Packets\tNum_Tx_Bytes\tTx_Throughput_[bps]\t"
              << "Num_Rx_Packets\tNum_RX_Bytes\tNum_lost_packets\tRx_Throughput_[bps]\t"
              << "Average_Latency_[s]\tAverage_Jitter_[s]\tAverage_Number_of_hops\t"
              << "Simulation_time_[s]\n";

    VoipTotals voipUp;
    VoipTotals voipDown;
    TcpTotals tcpUp;
    TcpTotals tcpDown;

    for (const auto& [flowId, st] : monitor->GetFlowStats())
    {
        Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow(flowId);
        std::string proto;
        switch (t.protocol)
        {
        case 6:
            proto = "TCP";
            break;
        case 17:
            proto = "UDP";
            break;
        default:
            NS_ABORT_MSG("[WriteResults] unknown protocol " << uint16_t(t.protocol));
        }

        std::ostringstream id;
        id << flowId << "\t" << proto << "\t" << t.sourceAddress << "\t" << t.sourcePort << "\t"
           << t.destinationAddress << "\t" << t.destinationPort;

        const double throughput = st.rxBytes * 8.0 / config.simulationTime;
        if (config.voipUpload.Contains(t.destinationPort))
        {
            id << "\t VoIP upload";
            voipUp.Add(st);
        }
        else if (config.voipDownload.Contains(t.destinationPort))
        {
            id << "\t VoIP download";
            voipDown.Add(st);
        }
        else if (config.tcpUpload.Contains(t.destinationPort))
        {
            id << "\t TCP upload";
            tcpUp.flows++;
            tcpUp.throughput += throughput;
        }
        else if (config.tcpDownload.Contains(t.destinationPort))
        {
            id << "\t TCP download";
            tcpDown.flows++;
            tcpDown.throughput += throughput;
        }

        WriteFlowLine(flowsFile, id.str(), st, config.simulationTime);
    }

    if (config.verbose > 0)
    {
        std::cout << "\nAveraged per packet, not per flow:\n";
        if (voipUp.rxPackets > 0)
        {
            std::cout << " Average VoIP upload latency [s]:\t" << voipUp.delay / voipUp.rxPackets
                      << "\n Average VoIP upload jitter [s]:\t" << voipUp.jitter / voipUp.rxPackets
                      << "\n";
        }
        if (voipDown.rxPackets > 0)
        {
            std::cout << " Average VoIP download latency [s]:\t"
                      << voipDown.delay / voipDown.rxPackets
                      << "\n Average VoIP download jitter [s]:\t"
                      << voipDown.jitter / voipDown.rxPackets << "\n";
        }
        std::cout << " Total TCP upload throughput [bps]:\t" << tcpUp.throughput
                  << "\n Total TCP download throughput [bps]:\t" << tcpDown.throughput << "\n";
    }

    std::ofstream ofs(config.outputFileName + "_average.txt",
                      std::ofstream::out | std::ofstream::app);
    ofs << config.outputFileSurname << "\t";
    WriteVoipColumns(ofs, "upload", voipUp);
    WriteVoipColumns(ofs, "download", voipDown);
    ofs << "Number TCP upload flows\t" << tcpUp.flows << "\t"
        << "Total TCP upload throughput [bps]\t" << tcpUp.throughput << "\t"
        << "Number TCP download flows\t" << tcpDown.flows << "\t"
        << "Total TCP download throughput [bps]\t" << tcpDown.throughput << "\t";
    // video is not simulated; the columns are kept so that the file has the v199 layout
    ofs << "Number video download flows\t" << 0 << "\t"
        << "Total video download throughput [bps]\t" << 0 << "\t";
    ofs << "Duration of the simulation [s]\t" << config.simulationTime << "\n";
}

} // namespace sweetspot
