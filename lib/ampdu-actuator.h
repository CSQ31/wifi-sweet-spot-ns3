/*
 * Set the maximum A-MPDU size of a node's Wi-Fi MAC.
 */

#ifndef SWEETSPOT_AMPDU_ACTUATOR_H
#define SWEETSPOT_AMPDU_ACTUATOR_H

#include <cstdint>

namespace sweetspot
{

/// Access categories whose maximum A-MPDU size is changed (bit mask).
enum AcMask : uint8_t
{
    AC_MASK_BE = 0x01,
    AC_MASK_BK = 0x02,
    AC_MASK_VI = 0x04,
    AC_MASK_VO = 0x08,
    AC_MASK_ALL = 0x0f, ///< what v199 changes
};

/**
 * Set <AC>_MaxAmpduSize of every Wi-Fi device of a node.
 *
 * Aborts if the attribute path matches no object: ns-3 Config::SetFailSafe
 * would otherwise silently do nothing (this is how the ns-3.48 port of v199
 * once ran without any A-MPDU change).
 *
 * @param nodeId node id
 * @param bytes maximum A-MPDU size [bytes]; 0 disables A-MPDU
 * @param acs access categories to change
 */
void SetMaxAmpduSize(uint32_t nodeId, uint32_t bytes, uint8_t acs = AC_MASK_ALL);

} // namespace sweetspot

#endif // SWEETSPOT_AMPDU_ACTUATOR_H
