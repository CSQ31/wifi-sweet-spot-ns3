/*
 * End-of-simulation results, in the formats of v199:
 *   <name>_<surname>_flows.txt   one line per flow (appended)
 *   <name>_average.txt           one line per run (appended), the totals of
 *                                every application class
 */

#ifndef SWEETSPOT_RESULT_WRITER_H
#define SWEETSPOT_RESULT_WRITER_H

#include "ns3/flow-monitor.h"
#include "ns3/ipv4-flow-classifier.h"

#include <cstdint>
#include <string>

namespace sweetspot
{

/// Destination ports [firstPort, firstPort + count) of an application class.
struct PortRange
{
    uint16_t firstPort = 0; ///< first port
    uint16_t count = 0;     ///< number of flows

    /**
     * @param port a destination port
     * @return true if the port is in the range
     */
    bool Contains(uint16_t port) const
    {
        return port >= firstPort && port < firstPort + count;
    }
};

/// What WriteResults needs to know about the run.
struct ResultConfig
{
    std::string outputFileName;    ///< first part of the output file names
    std::string outputFileSurname; ///< second part (not used in the average file name)
    double simulationTime = 0;     ///< duration of the traffic [s]
    PortRange voipUpload;          ///< VoIP upload flows
    PortRange voipDownload;        ///< VoIP download flows
    PortRange tcpUpload;           ///< TCP upload flows
    PortRange tcpDownload;         ///< TCP download flows
    uint32_t verbose = 0;          ///< > 0 prints the totals
};

/**
 * Write the per-flow and the average results.
 *
 * @param monitor flow monitor
 * @param classifier its classifier
 * @param config run description
 */
void WriteResults(ns3::Ptr<ns3::FlowMonitor> monitor,
                  ns3::Ptr<ns3::Ipv4FlowClassifier> classifier,
                  const ResultConfig& config);

} // namespace sweetspot

#endif // SWEETSPOT_RESULT_WRITER_H
