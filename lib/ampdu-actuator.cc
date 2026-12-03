#include "ampdu-actuator.h"

#include "ns3/config.h"
#include "ns3/fatal-error.h"
#include "ns3/uinteger.h"

#include <sstream>
#include <string>

namespace sweetspot
{

void
SetMaxAmpduSize(uint32_t nodeId, uint32_t bytes, uint8_t acs)
{
    // Same order as v199's ModifyAmpdu()
    static const struct
    {
        AcMask mask;
        const char* name;
    } attributes[] = {
        {AC_MASK_VI, "VI_MaxAmpduSize"},
        {AC_MASK_VO, "VO_MaxAmpduSize"},
        {AC_MASK_BE, "BE_MaxAmpduSize"},
        {AC_MASK_BK, "BK_MaxAmpduSize"},
    };

    for (const auto& attribute : attributes)
    {
        if ((acs & attribute.mask) == 0)
        {
            continue;
        }
        std::ostringstream path;
        path << "/NodeList/" << nodeId << "/DeviceList/*/$ns3::WifiNetDevice/Mac/"
             << attribute.name;
        if (!ns3::Config::SetFailSafe(path.str(), ns3::UintegerValue(bytes)))
        {
            NS_FATAL_ERROR("[SetMaxAmpduSize] no object matched " << path.str());
        }
    }
}

} // namespace sweetspot
